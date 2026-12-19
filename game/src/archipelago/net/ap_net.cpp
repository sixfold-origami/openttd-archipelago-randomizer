/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_net.cpp Connection to an Archipelago server, implemented with apclientpp. */

#include "ap_net.h"

#include <apclient.hpp>

#include <cstdlib>
#include <filesystem>
#include <list>
#include <set>
#include <string>

namespace apnet {

/**
 * Find the system's bundle of trusted certificate authorities.
 *
 * Release builds link a static OpenSSL whose built-in search path points at the machine it was built on, so
 * the usual distribution locations are checked instead. Windows reads its own certificate store, so this
 * returns an empty string there.
 */
static std::string FindCaBundle()
{
#ifdef _WIN32
	return {};
#else
	if (const char *env = std::getenv("SSL_CERT_FILE"); env != nullptr && *env != '\0') return env;
	static const char *const candidates[] = {
		"/etc/ssl/certs/ca-certificates.crt", // Debian, Ubuntu, Arch, Gentoo
		"/etc/pki/tls/certs/ca-bundle.crt", // Fedora, RHEL
		"/etc/ssl/ca-bundle.pem", // openSUSE
		"/etc/ssl/cert.pem", // Alpine, macOS
		"/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", // Fedora, RHEL
	};
	std::error_code ec;
	for (const char *path : candidates) {
		if (std::filesystem::is_regular_file(path, ec)) return path;
	}
	return {};
#endif
}

/** Receive every item, including our own finds and the starting inventory. */
static constexpr int ITEMS_HANDLING_ALL = 0b111;

/** Whether an address names a server on this machine. */
static bool IsLocalAddress(const std::string &uri)
{
	for (const char *host : {"localhost", "127.0.0.1", "[::1]"}) {
		size_t length = std::char_traits<char>::length(host);
		if (uri.compare(0, length, host) == 0 && (uri.size() == length || uri[length] == ':' || uri[length] == '/')) return true;
	}
	return false;
}

/**
 * The address to hand to the connection library.
 *
 * Without a scheme the library tries an encrypted connection first, which a server on this machine almost never
 * offers, so local addresses go straight to an unencrypted one.
 */
static std::string ConnectionUri(const std::string &uri)
{
	if (uri.find("://") == std::string::npos && IsLocalAddress(uri)) return "ws://" + uri;
	return uri;
}

struct Client::Impl {
	Callbacks callbacks;
	APClient client;
	/** Set while the first attempt of an address without a scheme is running; the library retries the other scheme if it fails. */
	bool scheme_retry_pending;
	/** Set while the server has introduced itself but the names of items and locations have not arrived yet. */
	bool room_info_waiting = false;

	Impl(const std::string &uuid, const std::string &game, const std::string &uri, Callbacks cbs)
		: callbacks(std::move(cbs)), client(uuid, game, ConnectionUri(uri), FindCaBundle()),
		scheme_retry_pending(ConnectionUri(uri).find("://") == std::string::npos)
	{
		this->client.set_room_info_handler([this]() {
			this->scheme_retry_pending = false;
			/* Items received before the names arrive would be shown as "Unknown", so logging in waits for them. */
			if (this->client.is_data_package_valid()) {
				this->room_info_waiting = false;
				if (this->callbacks.on_room_info) this->callbacks.on_room_info();
			} else {
				this->room_info_waiting = true;
			}
		});
		this->client.set_data_package_changed_handler([this](const nlohmann::json &) {
			if (!this->room_info_waiting) return;
			this->room_info_waiting = false;
			if (this->callbacks.on_room_info) this->callbacks.on_room_info();
		});
		this->client.set_slot_connected_handler([this](const nlohmann::json &slot_data) {
			if (this->callbacks.on_slot_connected) this->callbacks.on_slot_connected(slot_data.dump(), this->client.get_checked_locations());
		});
		this->client.set_slot_refused_handler([this](const std::list<std::string> &errors) {
			if (this->callbacks.on_slot_refused) this->callbacks.on_slot_refused({errors.begin(), errors.end()});
		});
		this->client.set_items_received_handler([this](const std::list<APClient::NetworkItem> &items) {
			if (this->callbacks.on_items_received) this->callbacks.on_items_received(Convert(items));
		});
		this->client.set_location_info_handler([this](const std::list<APClient::NetworkItem> &items) {
			if (this->callbacks.on_location_info) this->callbacks.on_location_info(Convert(items));
		});
		this->client.set_location_checked_handler([this](const std::list<int64_t> &locations) {
			if (this->callbacks.on_locations_checked) this->callbacks.on_locations_checked({locations.begin(), locations.end()});
		});
		this->client.set_bounced_handler([this](const nlohmann::json &bounce) {
			if (this->callbacks.on_bounced) this->callbacks.on_bounced(bounce.dump());
		});
		this->client.set_print_handler([this](const std::string &text) {
			if (this->callbacks.on_print) this->callbacks.on_print({TextPart{TextKind::Plain, text, {}}}, true);
		});
		this->client.set_print_json_handler([this](const APClient::PrintJSONArgs &message) {
			if (this->callbacks.on_print) this->callbacks.on_print(this->Render(message.data), this->ConcernsSelf(message));
		});
		this->client.set_socket_error_handler([this](const std::string &error) {
			/* The library then retries with the other scheme, so only a failure of that attempt is reported. */
			if (this->scheme_retry_pending) {
				this->scheme_retry_pending = false;
				return;
			}
			if (this->callbacks.on_disconnected) this->callbacks.on_disconnected(error.empty() ? "connection error" : error);
		});
		this->client.set_socket_disconnected_handler([this]() {
			if (this->callbacks.on_disconnected) this->callbacks.on_disconnected("disconnected from server");
		});
	}

	static std::vector<NetworkItem> Convert(const std::list<APClient::NetworkItem> &items)
	{
		std::vector<NetworkItem> out;
		out.reserve(items.size());
		for (const auto &item : items) out.push_back({item.item, item.location, item.player, item.flags, item.index});
		return out;
	}

	static TextKind ItemKind(unsigned flags)
	{
		if (flags & ITEM_FLAG_PROGRESSION) return TextKind::ItemProgression;
		if (flags & ITEM_FLAG_TRAP) return TextKind::ItemTrap;
		if (flags & ITEM_FLAG_USEFUL) return TextKind::ItemUseful;
		return TextKind::ItemFiller;
	}

	/**
	 * Whether a server message matters to the connected player.
	 *
	 * Items and hints matter to the player who finds them and the player who receives them, and status changes to
	 * the player they are about. Everything else, such as chat, countdowns and command output, matters to everyone.
	 */
	bool ConcernsSelf(const APClient::PrintJSONArgs &message) const
	{
		if (message.type == "ItemSend" || message.type == "ItemCheat" || message.type == "Hint") {
			if (message.receiving != nullptr && this->client.slot_concerns_self(*message.receiving)) return true;
			return message.item != nullptr && this->client.slot_concerns_self(message.item->player);
		}

		static const std::set<std::string> status_types = {"Join", "Part", "TagsChanged", "Goal", "Release", "Collect"};
		if (status_types.count(message.type) != 0 && message.slot != nullptr) {
			/* Slot numbers repeat across teams. */
			if (message.team != nullptr && *message.team != this->client.get_team_number()) return false;
			return this->client.slot_concerns_self(*message.slot);
		}
		return true;
	}

	/** Resolve ids in a server message to names and tag each part with what it refers to. */
	std::vector<TextPart> Render(const std::list<APClient::TextNode> &nodes) const
	{
		std::vector<TextPart> parts;
		for (const auto &node : nodes) {
			TextPart part;
			part.text = node.text;
			if (node.type == "player_id") {
				int slot = std::stoi(node.text);
				part.text = this->client.get_player_alias(slot);
				part.kind = this->client.slot_concerns_self(slot) ? TextKind::PlayerSelf : TextKind::PlayerOther;
			} else if (node.type == "player_name") {
				part.kind = TextKind::PlayerOther;
			} else if (node.type == "item_id") {
				part.text = this->client.get_item_name(std::stoll(node.text), this->client.get_player_game(node.player));
				part.kind = ItemKind(node.flags);
			} else if (node.type == "item_name") {
				part.kind = ItemKind(node.flags);
			} else if (node.type == "location_id") {
				part.text = this->client.get_location_name(std::stoll(node.text), this->client.get_player_game(node.player));
				part.kind = TextKind::Location;
			} else if (node.type == "location_name") {
				part.kind = TextKind::Location;
			} else if (node.type == "entrance_name") {
				part.kind = TextKind::Entrance;
			} else if (node.type == "color") {
				part.kind = TextKind::Colour;
				part.colour = node.color;
			}
			parts.push_back(std::move(part));
		}
		return parts;
	}
};

Client::Client(const std::string &uuid, const std::string &game, const std::string &uri, Callbacks callbacks)
	: impl(std::make_unique<Impl>(uuid, game, uri, std::move(callbacks)))
{
}

Client::~Client() = default;

void Client::Poll()
{
	this->impl->client.poll();
}

State Client::GetState() const
{
	switch (this->impl->client.get_state()) {
		case APClient::State::SOCKET_CONNECTING: return State::SocketConnecting;
		case APClient::State::SOCKET_CONNECTED: return State::SocketConnected;
		case APClient::State::ROOM_INFO: return State::RoomInfo;
		case APClient::State::SLOT_CONNECTED: return State::SlotConnected;
		default: return State::Disconnected;
	}
}

bool Client::ConnectSlot(const std::string &name, const std::string &password, const std::vector<std::string> &tags)
{
	return this->impl->client.ConnectSlot(name, password, ITEMS_HANDLING_ALL, {tags.begin(), tags.end()}, {0, 6, 0});
}

bool Client::ConnectUpdateTags(const std::vector<std::string> &tags)
{
	return this->impl->client.ConnectUpdate(false, 0, true, {tags.begin(), tags.end()});
}

bool Client::LocationChecks(const std::vector<int64_t> &locations)
{
	return this->impl->client.LocationChecks({locations.begin(), locations.end()});
}

bool Client::LocationScouts(const std::vector<int64_t> &locations)
{
	return this->impl->client.LocationScouts({locations.begin(), locations.end()}, 0);
}

bool Client::StatusGoal()
{
	return this->impl->client.StatusUpdate(APClient::ClientStatus::GOAL);
}

bool Client::Say(const std::string &text)
{
	return this->impl->client.Say(text);
}

bool Client::Bounce(const std::string &data_json, const std::vector<std::string> &tags)
{
	return this->impl->client.Bounce(nlohmann::json::parse(data_json), {}, {}, {tags.begin(), tags.end()});
}

int Client::GetPlayerNumber() const
{
	return this->impl->client.get_player_number();
}

std::string Client::GetSeed() const
{
	return this->impl->client.get_seed();
}

std::string Client::GetPlayerAlias(int slot) const
{
	return this->impl->client.get_player_alias(slot);
}

std::string Client::GetPlayerGame(int slot) const
{
	return this->impl->client.get_player_game(slot);
}

std::string Client::GetItemName(int64_t item, const std::string &game) const
{
	return this->impl->client.get_item_name(item, game);
}

std::string Client::GetLocationName(int64_t location, const std::string &game) const
{
	return this->impl->client.get_location_name(location, game);
}

double Client::GetServerTime() const
{
	return this->impl->client.get_server_time();
}

} // namespace apnet
