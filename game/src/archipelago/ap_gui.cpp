/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ap_gui.cpp Windows of the Archipelago integration. */

#include "../stdafx.h"
#include "ap_gui.h"
#include "ap_items.h"
#include "ap_missions.h"
#include "ap_session.h"
#include "ap_state.h"
#include "../core/geometry_func.hpp"
#include "../error.h"
#include "../gfx_func.h"
#include "../palette_func.h"
#include "../openttd.h"
#include "../querystring_gui.h"
#include "../strings_func.h"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../table/strings.h"

#include <cctype>

#include "../safeguards.h"

/* -------------------------------------------------------------------------------- */
/* Colours                                                                           */
/* -------------------------------------------------------------------------------- */

/** First palette index that is animated; such colours cycle and are unsuitable for text. */
static constexpr int PALETTE_ANIMATED_START = 0xE3;

/** The palette colour closest to an RGB colour, as a text colour. */
static TextColour PaletteColour(uint32_t rgb)
{
	int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
	int best = 1;
	long best_distance = LONG_MAX;
	for (int i = 1; i < PALETTE_ANIMATED_START; i++) {
		const Colour &c = _cur_palette.palette[i];
		long dr = c.r - r, dg = c.g - g, db = c.b - b;
		long distance = dr * dr * 2 + dg * dg * 4 + db * db * 3;
		if (distance < best_distance) {
			best_distance = distance;
			best = i;
		}
	}
	return static_cast<TextColour>(best | TC_IS_PALETTE_COLOUR);
}

/** The colours the Archipelago text client uses, by name. */
static uint32_t NamedColourRgb(const std::string &name)
{
	static const std::pair<const char *, uint32_t> colours[] = {
		{"black", 0x000000}, {"red", 0xEE0000}, {"green", 0x00FF7F}, {"yellow", 0xFAFAD2}, {"blue", 0x6495ED},
		{"magenta", 0xEE00EE}, {"cyan", 0x00EEEE}, {"white", 0xFFFFFF}, {"slateblue", 0x6D8BE8}, {"plum", 0xAF99EF},
		{"salmon", 0xFA8072}, {"orange", 0xFF7700},
	};
	for (const auto &[n, rgb] : colours) {
		if (name == n) return rgb;
	}
	return 0xFFFFFF;
}

static TextColour KindColour(apnet::TextKind kind, const std::string &colour = {})
{
	using apnet::TextKind;
	switch (kind) {
		case TextKind::PlayerSelf: return PaletteColour(0xEE00EE);
		case TextKind::PlayerOther: return PaletteColour(0xFAFAD2);
		case TextKind::ItemProgression: return PaletteColour(0xAF99EF);
		case TextKind::ItemUseful: return PaletteColour(0x6D8BE8);
		case TextKind::ItemTrap: return PaletteColour(0xFA8072);
		case TextKind::ItemFiller: return PaletteColour(0x00EEEE);
		case TextKind::Location: return PaletteColour(0x00FF7F);
		case TextKind::Entrance: return PaletteColour(0x6495ED);
		case TextKind::Colour: return PaletteColour(NamedColourRgb(colour));
		default: return TC_WHITE;
	}
}

static TextColour ItemFlagsColour(unsigned flags)
{
	if (flags & apnet::ITEM_FLAG_PROGRESSION) return KindColour(apnet::TextKind::ItemProgression);
	if (flags & apnet::ITEM_FLAG_TRAP) return KindColour(apnet::TextKind::ItemTrap);
	if (flags & apnet::ITEM_FLAG_USEFUL) return KindColour(apnet::TextKind::ItemUseful);
	return KindColour(apnet::TextKind::ItemFiller);
}

/* -------------------------------------------------------------------------------- */
/* Text layout                                                                       */
/* -------------------------------------------------------------------------------- */

/** A run of text in one colour. */
struct ApSegment {
	std::string text;
	TextColour colour;
};

/** One logical line before wrapping, optionally tied to a shop slot. */
struct ApLine {
	std::vector<ApSegment> segments;
	int shop_index = -1;
};

/** A logical line consisting of one run of text. */
static ApLine TextLine(std::string text, TextColour colour)
{
	ApLine line;
	line.segments.push_back({std::move(text), colour});
	return line;
}

/** A piece of a wrapped row, already positioned. */
struct ApRowPiece {
	int x;
	std::string text;
	TextColour colour;
};

/** One row on screen. */
struct ApRow {
	std::vector<ApRowPiece> pieces;
	int shop_index = -1;
};

/** Wrap logical lines to a width, keeping each segment's colour. */
static std::vector<ApRow> WrapLines(const std::vector<ApLine> &lines, int width)
{
	std::vector<ApRow> rows;
	const int indent = GetCharacterWidth(FS_NORMAL, ' ') * 2;
	for (const ApLine &line : lines) {
		ApRow row;
		row.shop_index = line.shop_index;
		int x = 0;
		for (const ApSegment &segment : line.segments) {
			size_t start = 0;
			while (start < segment.text.size()) {
				/* Take one word together with the spaces that follow it. */
				size_t end = segment.text.find(' ', start);
				end = end == std::string::npos ? segment.text.size() : segment.text.find_first_not_of(' ', end);
				if (end == std::string::npos) end = segment.text.size();
				std::string word = segment.text.substr(start, end - start);
				start = end;

				int w = GetStringBoundingBox(word).width;
				if (x > indent && x + w > width) {
					rows.push_back(std::move(row));
					row = ApRow{};
					row.shop_index = line.shop_index;
					x = indent;
				}
				if (!row.pieces.empty() && row.pieces.back().colour == segment.colour) {
					row.pieces.back().text += word;
				} else {
					row.pieces.push_back({x, word, segment.colour});
				}
				x += w;
			}
		}
		rows.push_back(std::move(row));
	}
	return rows;
}

static std::string FormatNumber(int64_t amount)
{
	return GetString(STR_AP_NUMBER, amount);
}

static std::string FormatMoney(int64_t amount)
{
	return GetString(STR_AP_MONEY, Money(amount));
}

static bool ContainsIgnoringCase(const std::string &haystack, const std::string &needle)
{
	if (needle.empty()) return true;
	auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
			[](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
	return it != haystack.end();
}

/* -------------------------------------------------------------------------------- */
/* Connect window                                                                    */
/* -------------------------------------------------------------------------------- */

enum ApConnectWidgets : WidgetID {
	WID_APC_SERVER,
	WID_APC_SLOT,
	WID_APC_PASSWORD,
	WID_APC_STATUS,
	WID_APC_CONNECT,
	WID_APC_DISCONNECT,
};

struct ApConnectWindow : Window {
	QueryString server_editbox{512, 256};
	QueryString slot_editbox{256, 64};
	QueryString password_editbox{256, 64};

	ApConnectWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->InitNested(number);
		const ApConnectionSettings &settings = ApGetConnectionSettings();
		this->server_editbox.text.Assign(settings.server);
		this->slot_editbox.text.Assign(settings.slot);
		this->password_editbox.text.Assign(settings.password);
		this->querystrings[WID_APC_SERVER] = &this->server_editbox;
		this->querystrings[WID_APC_SLOT] = &this->slot_editbox;
		this->querystrings[WID_APC_PASSWORD] = &this->password_editbox;
		this->server_editbox.ok_button = WID_APC_CONNECT;
		this->slot_editbox.ok_button = WID_APC_CONNECT;
		this->password_editbox.ok_button = WID_APC_CONNECT;
		this->password_editbox.masked = true;
		this->SetFocusedWidget(WID_APC_SLOT);
		this->OnInvalidateData();
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget == WID_APC_STATUS) size.height = std::max<uint>(size.height, GetCharacterHeight(FS_NORMAL) * 3);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_APC_STATUS) return;
		DrawStringMultiLine(r, GetString(STR_JUST_RAW_STRING, ApGetStatusText()), TC_BLACK, SA_CENTER);
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_APC_CONNECT: {
				ApConnectionSettings &settings = ApGetConnectionSettings();
				settings.server = this->server_editbox.text.GetText();
				settings.slot = this->slot_editbox.text.GetText();
				settings.password = this->password_editbox.text.GetText();
				ApSaveConnectionSettings();
				ApConnect();
				break;
			}
			case WID_APC_DISCONNECT:
				ApDisconnect();
				break;
		}
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		this->SetWidgetDisabledState(WID_APC_DISCONNECT, ApGetStatus() == ApConnectionStatus::Disconnected);
		this->SetWidgetDirty(WID_APC_STATUS);
		this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_ap_connect_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, COLOUR_GREY),
		NWidget(WWT_CAPTION, COLOUR_GREY), SetStringTip(STR_AP_CONNECT_CAPTION),
	EndContainer(),
	NWidget(WWT_PANEL, COLOUR_GREY),
		NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0), SetPadding(WidgetDimensions::unscaled.sparse),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
				NWidget(WWT_TEXT, INVALID_COLOUR), SetMinimalSize(80, 0), SetStringTip(STR_AP_SERVER),
				NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APC_SERVER), SetMinimalSize(220, 0), SetFill(1, 0), SetStringTip(STR_AP_SERVER_OSKTITLE),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
				NWidget(WWT_TEXT, INVALID_COLOUR), SetMinimalSize(80, 0), SetStringTip(STR_AP_SLOT),
				NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APC_SLOT), SetMinimalSize(220, 0), SetFill(1, 0), SetStringTip(STR_AP_SLOT_OSKTITLE),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
				NWidget(WWT_TEXT, INVALID_COLOUR), SetMinimalSize(80, 0), SetStringTip(STR_AP_PASSWORD),
				NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APC_PASSWORD), SetMinimalSize(220, 0), SetFill(1, 0), SetStringTip(STR_AP_PASSWORD_OSKTITLE),
			EndContainer(),
			NWidget(WWT_EMPTY, INVALID_COLOUR, WID_APC_STATUS), SetFill(1, 0),
			NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
				NWidget(WWT_PUSHTXTBTN, COLOUR_GREY, WID_APC_CONNECT), SetFill(1, 0), SetStringTip(STR_AP_CONNECT, STR_AP_CONNECT_TOOLTIP),
				NWidget(WWT_PUSHTXTBTN, COLOUR_GREY, WID_APC_DISCONNECT), SetFill(1, 0), SetStringTip(STR_AP_DISCONNECT, STR_AP_DISCONNECT_TOOLTIP),
			EndContainer(),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _ap_connect_desc(
	WDP_CENTER, "archipelago_connect", 0, 0,
	WC_ARCHIPELAGO_CONNECT, WC_NONE,
	{},
	_nested_ap_connect_widgets
);

void ShowApConnectWindow()
{
	AllocateWindowDescFront<ApConnectWindow>(_ap_connect_desc, 0);
}

/* -------------------------------------------------------------------------------- */
/* Main window                                                                       */
/* -------------------------------------------------------------------------------- */

enum ApWindowWidgets : WidgetID {
	WID_APW_CAPTION,
	WID_APW_TAB_MISSIONS,
	WID_APW_TAB_SHOP,
	WID_APW_TAB_GOAL,
	WID_APW_TAB_MESSAGES,
	WID_APW_TAB_CONNECTION,
	WID_APW_TOP_SELECTION,
	WID_APW_FILTER,
	WID_APW_TIER,
	WID_APW_SHOW_DONE,
	WID_APW_SHOW_LOCKED,
	WID_APW_LIST,
	WID_APW_SCROLLBAR,
	WID_APW_BOTTOM_SELECTION,
	WID_APW_CHAT,
	WID_APW_SEND,
};

/** What the main window is showing. */
enum class ApTab : uint8_t {
	Missions,
	Shop,
	Goal,
	Messages,
};

static const std::string TIER_KEYS[] = {"easy", "medium", "hard", "extreme"};
static const char *const TIER_NAMES[] = {"Easy", "Medium", "Hard", "Extreme"};
static const StringID TIER_FILTER_STRINGS[] = {STR_AP_TIER_ALL, STR_AP_TIER_EASY, STR_AP_TIER_MEDIUM, STR_AP_TIER_HARD, STR_AP_TIER_EXTREME};

struct ApWindow : Window {
	ApTab tab = ApTab::Missions;
	QueryString filter_editbox{256, 64};
	QueryString chat_editbox{1024, 256};
	int tier_filter = 0; ///< 0 for every tier, otherwise one more than the tier index.
	bool show_done = false;
	bool show_locked = true;
	Scrollbar *vscroll = nullptr;
	std::vector<ApRow> rows;
	int layout_width = 0;
	bool follow_log = true; ///< Keep the newest message in view on the messages tab.

	ApWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_APW_SCROLLBAR);
		this->FinishInitNested(number);
		this->querystrings[WID_APW_FILTER] = &this->filter_editbox;
		this->querystrings[WID_APW_CHAT] = &this->chat_editbox;
		this->filter_editbox.cancel_button = QueryString::ACTION_CLEAR;
		this->chat_editbox.ok_button = WID_APW_SEND;
		this->SetTab(ApTab::Missions);
	}

	void SetTab(ApTab new_tab)
	{
		this->tab = new_tab;
		this->SetWidgetLoweredState(WID_APW_TAB_MISSIONS, new_tab == ApTab::Missions);
		this->SetWidgetLoweredState(WID_APW_TAB_SHOP, new_tab == ApTab::Shop);
		this->SetWidgetLoweredState(WID_APW_TAB_GOAL, new_tab == ApTab::Goal);
		this->SetWidgetLoweredState(WID_APW_TAB_MESSAGES, new_tab == ApTab::Messages);
		this->GetWidget<NWidgetStacked>(WID_APW_TOP_SELECTION)->SetDisplayedPlane(new_tab == ApTab::Missions ? 0 : SZSP_HORIZONTAL);
		this->GetWidget<NWidgetStacked>(WID_APW_BOTTOM_SELECTION)->SetDisplayedPlane(new_tab == ApTab::Messages ? 0 : SZSP_HORIZONTAL);
		this->ReInit();
		this->follow_log = true;
		this->Rebuild();
		this->vscroll->SetPosition(new_tab == ApTab::Messages ? std::max(0, this->vscroll->GetCount() - this->vscroll->GetCapacity()) : 0);
	}

	std::vector<ApLine> BuildMissionLines() const
	{
		std::vector<ApLine> lines;
		std::string filter{this->filter_editbox.text.GetText()};
		for (size_t t = 0; t < std::size(TIER_KEYS); t++) {
			if (this->tier_filter != 0 && this->tier_filter != static_cast<int>(t) + 1) continue;
			const std::string &tier = TIER_KEYS[t];
			bool open = ApIsTierOpen(tier);
			int total = 0;
			for (const ApMission &m : _ap_state.slot_data.missions) total += m.tier == tier;
			if (total == 0) continue;

			std::string header = std::string(TIER_NAMES[t]) + " missions: " + fmt::format("{}", ApMissionsDone(tier)) + " of " + fmt::format("{}", total) + " completed";
			if (!open && t > 0) {
				auto it = _ap_state.slot_data.tier_unlock_count.find(TIER_KEYS[t - 1]);
				int needed = (it == _ap_state.slot_data.tier_unlock_count.end() ? 0 : it->second) - ApMissionsDone(TIER_KEYS[t - 1]);
				header += " (locked: complete " + fmt::format("{}", needed) + " more " + TIER_NAMES[t - 1] + " missions)";
			}
			if (!open && !this->show_locked) {
				lines.push_back(TextLine(header, TC_GOLD));
				continue;
			}

			std::vector<ApLine> tier_lines;
			for (const ApMission &m : _ap_state.slot_data.missions) {
				if (m.tier != tier) continue;
				bool done = ApIsMissionDone(m);
				if (done && !this->show_done) continue;
				std::string text = ApMissionText(m);
				if (!ContainsIgnoringCase(text, filter)) continue;

				ApProgress p = ApMissionProgress(m);
				TextColour colour = done ? TC_GREEN : (open ? TC_WHITE : TC_GREY);
				std::string progress = done ? "  done" : "  (" + FormatNumber(std::min(p.current, p.target)) + " / " + FormatNumber(p.target) + ")";
				tier_lines.push_back({{{(done ? "[x] " : "[ ] ") + text, colour}, {progress, TC_LIGHT_BLUE}}});
			}
			if (tier_lines.empty() && !filter.empty()) continue;
			lines.push_back(TextLine(header, TC_GOLD));
			lines.insert(lines.end(), tier_lines.begin(), tier_lines.end());
		}
		if (lines.empty()) lines.push_back(TextLine("No missions match.", TC_GREY));
		return lines;
	}

	std::vector<ApLine> BuildShopLines() const
	{
		std::vector<ApLine> lines;
		const auto &shop = _ap_state.slot_data.shop;
		lines.push_back(TextLine("Click a slot to buy it. Completed missions open more slots.", TC_GOLD));
		for (size_t i = 0; i < shop.size(); i++) {
			if (!ApIsShopSlotVisible(i)) {
				int remaining = static_cast<int>(shop.size() - i);
				lines.push_back({{{fmt::format("{}", remaining) + " more slots open as you complete missions.", TC_GREY}}});
				break;
			}
			ApLine line;
			line.shop_index = static_cast<int>(i);
			bool bought = ApIsShopSlotBought(i);
			line.segments.push_back({FormatMoney(shop[i].price) + "  ", bought ? TC_GREY : TC_WHITE});
			if (const ApScoutInfo *scout = ApGetScout(shop[i].location); scout != nullptr) {
				line.segments.push_back({scout->item_name, bought ? TC_GREY : ItemFlagsColour(scout->flags)});
				line.segments.push_back({" for ", bought ? TC_GREY : TC_WHITE});
				line.segments.push_back({scout->player_name, bought ? TC_GREY : KindColour(scout->for_self ? apnet::TextKind::PlayerSelf : apnet::TextKind::PlayerOther)});
			} else {
				line.segments.push_back({"(connect to see what this holds)", TC_GREY});
			}
			if (bought) line.segments.push_back({"  bought", TC_GREEN});
			lines.push_back(std::move(line));
		}
		return lines;
	}

	std::vector<ApLine> BuildGoalLines() const
	{
		std::vector<ApLine> lines;
		lines.push_back(TextLine(_ap_state.goal_reached ? "Goal reached!" : "Meet every target at the same time to win.", TC_GOLD));
		for (const ApGoalPart &part : ApGoalProgress()) {
			bool met = part.progress.current >= part.progress.target;
			lines.push_back({{{part.name + ": ", TC_WHITE},
					{part.is_money ? FormatMoney(part.progress.current) + " / " + FormatMoney(part.progress.target)
							: FormatNumber(part.progress.current) + " / " + FormatNumber(part.progress.target), met ? TC_GREEN : TC_ORANGE}}});
		}
		return lines;
	}

	std::vector<ApLine> BuildMessageLines() const
	{
		std::vector<ApLine> lines;
		for (const ApLogLine &log : ApGetLog()) {
			ApLine line;
			for (const apnet::TextPart &part : log.parts) line.segments.push_back({part.text, KindColour(part.kind, part.colour)});
			lines.push_back(std::move(line));
		}
		if (lines.empty()) lines.push_back(TextLine("No messages yet.", TC_GREY));
		return lines;
	}

	/** Recompute the rows for the current tab and width. */
	void Rebuild()
	{
		const NWidgetBase *list = this->GetWidget<NWidgetBase>(WID_APW_LIST);
		this->layout_width = static_cast<int>(list->current_x) - WidgetDimensions::scaled.framerect.Horizontal();

		std::vector<ApLine> lines;
		if (!_ap_state.active && this->tab != ApTab::Messages) {
			lines.push_back(TextLine("Not in an Archipelago game. Use Connection to join your slot.", TC_GREY));
		} else {
			switch (this->tab) {
				case ApTab::Missions: lines = this->BuildMissionLines(); break;
				case ApTab::Shop: lines = this->BuildShopLines(); break;
				case ApTab::Goal: lines = this->BuildGoalLines(); break;
				case ApTab::Messages: lines = this->BuildMessageLines(); break;
			}
		}
		this->rows = WrapLines(lines, std::max(1, this->layout_width));

		bool at_bottom = this->vscroll->GetPosition() + this->vscroll->GetCapacity() >= this->vscroll->GetCount();
		this->vscroll->SetCount(this->rows.size());
		if (this->tab == ApTab::Messages && this->follow_log && at_bottom) {
			this->vscroll->SetPosition(std::max<int>(0, static_cast<int>(this->rows.size()) - this->vscroll->GetCapacity()));
		}
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_APW_CAPTION) return GetString(STR_AP_WINDOW_CAPTION_STATUS, ApGetStatusText());
		if (widget == WID_APW_TIER) return GetString(TIER_FILTER_STRINGS[this->tier_filter]);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		if (widget == WID_APW_LIST) {
			resize.height = GetCharacterHeight(FS_NORMAL);
			fill.height = resize.height;
			size.height = std::max<uint>(size.height, resize.height * 16 + padding.height);
		}
		if (widget == WID_APW_TIER) {
			for (StringID s : TIER_FILTER_STRINGS) size = maxdim(size, GetStringBoundingBox(s));
			size.width += padding.width;
			size.height += padding.height;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_APW_LIST) return;
		/* A black background keeps the light Archipelago text colours readable. */
		GfxFillRect(r.Shrink(WidgetDimensions::scaled.bevel), PC_BLACK);
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			for (const ApRowPiece &piece : it->pieces) {
				DrawString(tr.left + piece.x, tr.right, tr.top, piece.text, piece.colour);
			}
			tr.top += this->resize.step_height;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_APW_LIST, WidgetDimensions::scaled.framerect.Vertical());
		this->Rebuild();
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_APW_TAB_MISSIONS: this->SetTab(ApTab::Missions); break;
			case WID_APW_TAB_SHOP: this->SetTab(ApTab::Shop); break;
			case WID_APW_TAB_GOAL: this->SetTab(ApTab::Goal); break;
			case WID_APW_TAB_MESSAGES: this->SetTab(ApTab::Messages); break;
			case WID_APW_TAB_CONNECTION: ShowApConnectWindow(); break;

			case WID_APW_TIER:
				this->tier_filter = (this->tier_filter + 1) % static_cast<int>(std::size(TIER_FILTER_STRINGS));
				this->Rebuild();
				break;

			case WID_APW_SHOW_DONE:
				this->show_done = !this->show_done;
				this->SetWidgetLoweredState(WID_APW_SHOW_DONE, this->show_done);
				this->Rebuild();
				break;

			case WID_APW_SHOW_LOCKED:
				this->show_locked = !this->show_locked;
				this->SetWidgetLoweredState(WID_APW_SHOW_LOCKED, this->show_locked);
				this->Rebuild();
				break;

			case WID_APW_LIST: {
				if (this->tab != ApTab::Shop) break;
				auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_APW_LIST, WidgetDimensions::scaled.framerect.top);
				if (it == this->rows.end() || it->shop_index < 0) break;
				std::string error = ApBuyShopSlot(it->shop_index);
				if (!error.empty()) {
					ShowErrorMessage(GetEncodedString(STR_AP_CANNOT_BUY), GetEncodedString(STR_JUST_RAW_STRING, error), WL_INFO);
				}
				this->Rebuild();
				break;
			}

			case WID_APW_SEND: {
				std::string text{this->chat_editbox.text.GetText()};
				if (!text.empty()) ApSay(text);
				this->chat_editbox.text.Assign("");
				this->SetWidgetDirty(WID_APW_CHAT);
				break;
			}
		}
	}

	void OnEditboxChanged(WidgetID widget) override
	{
		if (widget == WID_APW_FILTER) this->Rebuild();
	}

	void OnScrollbarScroll([[maybe_unused]] WidgetID widget) override
	{
		this->follow_log = this->vscroll->GetPosition() + this->vscroll->GetCapacity() >= this->vscroll->GetCount();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->SetWidgetDirty(WID_APW_CAPTION);
		this->Rebuild();
	}

	/** Progress changes continuously while the game runs, so keep the numbers fresh. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(1), [this](auto) {
		if (this->tab == ApTab::Missions || this->tab == ApTab::Goal) this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_ap_window_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, COLOUR_GREY),
		NWidget(WWT_CAPTION, COLOUR_GREY, WID_APW_CAPTION),
		NWidget(WWT_SHADEBOX, COLOUR_GREY),
		NWidget(WWT_DEFSIZEBOX, COLOUR_GREY),
		NWidget(WWT_STICKYBOX, COLOUR_GREY),
	EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_TAB_MISSIONS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_MISSIONS, STR_AP_TAB_TOOLTIP),
		NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_TAB_SHOP), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_SHOP, STR_AP_TAB_TOOLTIP),
		NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_TAB_GOAL), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_GOAL, STR_AP_TAB_TOOLTIP),
		NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_TAB_MESSAGES), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_MESSAGES, STR_AP_TAB_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, COLOUR_GREY, WID_APW_TAB_CONNECTION), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_CONNECTION, STR_AP_TAB_TOOLTIP),
	EndContainer(),
	NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_TOP_SELECTION),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_PANEL, COLOUR_GREY), SetFill(1, 1), SetResize(1, 0),
				NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APW_FILTER), SetMinimalSize(120, 0), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 2, 2, 2),
						SetStringTip(STR_AP_FILTER_OSKTITLE, STR_AP_FILTER_TOOLTIP),
			EndContainer(),
			NWidget(WWT_PUSHTXTBTN, COLOUR_GREY, WID_APW_TIER), SetFill(0, 1), SetToolTip(STR_AP_TIER_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_SHOW_DONE), SetFill(0, 1), SetStringTip(STR_AP_SHOW_DONE, STR_AP_SHOW_DONE_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_SHOW_LOCKED), SetFill(0, 1), SetStringTip(STR_AP_SHOW_LOCKED, STR_AP_SHOW_LOCKED_TOOLTIP),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_INSET, COLOUR_GREY, WID_APW_LIST), SetMinimalSize(420, 0), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_APW_SCROLLBAR), SetToolTip(STR_AP_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, COLOUR_GREY, WID_APW_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_BOTTOM_SELECTION),
		NWidget(NWID_HORIZONTAL),
			NWidget(WWT_PANEL, COLOUR_GREY), SetFill(1, 1), SetResize(1, 0),
				NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APW_CHAT), SetMinimalSize(120, 0), SetFill(1, 0), SetResize(1, 0), SetPadding(2, 2, 2, 2),
						SetStringTip(STR_AP_CHAT_OSKTITLE, STR_AP_CHAT_TOOLTIP),
			EndContainer(),
			NWidget(WWT_PUSHTXTBTN, COLOUR_GREY, WID_APW_SEND), SetFill(0, 1), SetStringTip(STR_AP_SEND, STR_AP_SEND_TOOLTIP),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, COLOUR_GREY), SetFill(1, 1), SetResize(1, 0), EndContainer(),
		NWidget(WWT_RESIZEBOX, COLOUR_GREY),
	EndContainer(),
};

static WindowDesc _ap_window_desc(
	WDP_AUTO, "archipelago", 520, 320,
	WC_ARCHIPELAGO, WC_NONE,
	{},
	_nested_ap_window_widgets
);

void ShowApWindow(int tab)
{
	if (_game_mode != GM_NORMAL || tab == 4) {
		ShowApConnectWindow();
		return;
	}
	ApWindow *w = AllocateWindowDescFront<ApWindow>(_ap_window_desc, 0);
	if (w == nullptr) w = dynamic_cast<ApWindow *>(FindWindowById(WC_ARCHIPELAGO, 0));
	if (w != nullptr && tab >= 0 && tab <= static_cast<int>(ApTab::Messages)) w->SetTab(static_cast<ApTab>(tab));
}

void ApInvalidateWindows()
{
	InvalidateWindowData(WC_ARCHIPELAGO, 0);
	InvalidateWindowData(WC_ARCHIPELAGO_CONNECT, 0);
}
