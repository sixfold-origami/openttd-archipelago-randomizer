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
#include "ap_ruins.h"
#include "ap_stars.h"
#include "ap_state.h"
#include "../cargotype.h"
#include "../company_func.h"
#include "../core/geometry_func.hpp"
#include "../error.h"
#include "../gfx_func.h"
#include "../palette_func.h"
#include "../openttd.h"
#include "../querystring_gui.h"
#include "../strings_func.h"
#include "../town.h"
#include "../viewport_func.h"
#include "../timer/timer.h"
#include "../timer/timer_window.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../zoom_func.h"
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

/** What kind of row a logical line is drawn as. */
enum class ApLineStyle : uint8_t {
	Normal,
	Header, ///< A section title with a rule after it.
	Note, ///< Explanatory text, indented less and never clickable.
};

/** One logical line before wrapping. */
struct ApLine {
	std::vector<ApSegment> segments;
	ApLineStyle style = ApLineStyle::Normal;
	std::string right; ///< Text in the right-hand column, shown on the line's first row.
	TextColour right_colour = TC_LIGHT_BLUE;
	int progress = -1; ///< Progress bar fill in permille, or -1 for no bar.
	Colours bar_colour = COLOUR_GREEN;
	int shop_index = -1;
	uint32_t tile = UINT32_MAX; ///< Map tile the line points at, scrolled to when the line is clicked.
};

/** A logical line consisting of one run of text. */
static ApLine TextLine(std::string text, TextColour colour, ApLineStyle style = ApLineStyle::Normal)
{
	ApLine line;
	line.segments.push_back({std::move(text), colour});
	line.style = style;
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
	ApLineStyle style = ApLineStyle::Normal;
	std::string right; ///< Only set on the first row of a logical line.
	TextColour right_colour = TC_LIGHT_BLUE;
	int progress = -1;
	Colours bar_colour = COLOUR_GREEN;
	int shop_index = -1;
	uint32_t tile = UINT32_MAX;
	bool first = true; ///< Whether this is the first row of its logical line.
};

/** Width of the progress bar drawn in the right-hand column. */
static int ProgressBarWidth()
{
	return ScaleGUITrad(48);
}

/**
 * Wrap logical lines to a width, keeping each segment's colour.
 * @param right_width Width reserved on the right of lines that have a right-hand column.
 */
static std::vector<ApRow> WrapLines(const std::vector<ApLine> &lines, int width, int right_width)
{
	std::vector<ApRow> rows;
	const int indent = GetCharacterWidth(FS_NORMAL, ' ') * 3;
	for (const ApLine &line : lines) {
		bool has_right = !line.right.empty() || line.progress >= 0;
		int limit = std::max(indent * 2, has_right ? width - right_width : width);

		ApRow row;
		row.style = line.style;
		row.right = line.right;
		row.right_colour = line.right_colour;
		row.progress = line.progress;
		row.bar_colour = line.bar_colour;
		row.shop_index = line.shop_index;
		row.tile = line.tile;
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
				if (x > indent && x + w > limit) {
					rows.push_back(std::move(row));
					row = ApRow{};
					row.style = line.style;
					row.shop_index = line.shop_index;
					row.tile = line.tile;
					row.first = false;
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

static int Permille(int64_t current, int64_t target)
{
	if (target <= 0) return 1000;
	return static_cast<int>(std::clamp<int64_t>(current * 1000 / target, 0, 1000));
}

static bool ContainsIgnoringCase(const std::string &haystack, const std::string &needle)
{
	if (needle.empty()) return true;
	auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
			[](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
	return it != haystack.end();
}

/** The colour that stands for the state of the connection. */
static TextColour StatusColour()
{
	switch (ApGetStatus()) {
		case ApConnectionStatus::Connected: return ApIsLinkedToGame() || !ApIsActive() ? TC_GREEN : TC_ORANGE;
		case ApConnectionStatus::Connecting: return TC_YELLOW;
		default: return TC_RED;
	}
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
		if (widget == WID_APC_STATUS) size.height = std::max<uint>(size.height, GetCharacterHeight(FS_NORMAL) * 2 + WidgetDimensions::scaled.framerect.Vertical());
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_APC_STATUS) return;
		GfxFillRect(r.Shrink(WidgetDimensions::scaled.bevel), PC_BLACK);
		DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), GetString(STR_JUST_RAW_STRING, ApGetStatusText()), StatusColour(), SA_CENTER);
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
		NWidget(WWT_CLOSEBOX, COLOUR_BROWN),
		NWidget(WWT_CAPTION, COLOUR_BROWN), SetStringTip(STR_AP_CONNECT_CAPTION),
	EndContainer(),
	NWidget(WWT_PANEL, COLOUR_BROWN),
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
			NWidget(WWT_INSET, COLOUR_BROWN, WID_APC_STATUS), SetFill(1, 0), EndContainer(),
			NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
				NWidget(WWT_PUSHTXTBTN, COLOUR_GREEN, WID_APC_CONNECT), SetFill(1, 0), SetStringTip(STR_AP_CONNECT, STR_AP_CONNECT_TOOLTIP),
				NWidget(WWT_PUSHTXTBTN, COLOUR_RED, WID_APC_DISCONNECT), SetFill(1, 0), SetStringTip(STR_AP_DISCONNECT, STR_AP_DISCONNECT_TOOLTIP),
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
	WID_APW_TAB_STARS,
	WID_APW_TAB_RUINS,
	WID_APW_TAB_GOAL,
	WID_APW_TAB_MESSAGES,
	WID_APW_TAB_CONNECTION,
	WID_APW_TOP_SELECTION,
	WID_APW_FILTER,
	WID_APW_TIER_ALL,
	WID_APW_TIER_EASY,
	WID_APW_TIER_MEDIUM,
	WID_APW_TIER_HARD,
	WID_APW_TIER_EXTREME,
	WID_APW_SHOW_DONE,
	WID_APW_SHOW_LOCKED,
	WID_APW_LIST,
	WID_APW_SCROLLBAR,
	WID_APW_BOTTOM_SELECTION,
	WID_APW_CHAT,
	WID_APW_SEND,
	WID_APW_SUMMARY,
};

/** What the main window is showing. */
enum class ApTab : uint8_t {
	Missions,
	Shop,
	Stars,
	Ruins,
	Goal,
	Messages,
};

static const std::string TIER_KEYS[] = {"easy", "medium", "hard", "extreme"};
static const StringID TIER_HEADERS[] = {STR_AP_TIER_HEADER_EASY, STR_AP_TIER_HEADER_MEDIUM, STR_AP_TIER_HEADER_HARD, STR_AP_TIER_HEADER_EXTREME};
/** Text colours of the tiers, matching their filter buttons. */
static const TextColour TIER_COLOURS[] = {TC_GREEN, TC_YELLOW, TC_ORANGE, TC_RED};
/** Progress bar colours of the tiers. */
static const Colours TIER_BAR_COLOURS[] = {COLOUR_GREEN, COLOUR_YELLOW, COLOUR_ORANGE, COLOUR_RED};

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
	int right_width = 0; ///< Width of the right-hand column, including the progress bar.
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
		this->SetWidgetLoweredState(WID_APW_SHOW_LOCKED, this->show_locked);
		this->UpdateTierButtons();
		this->SetTab(ApTab::Missions);
	}

	void UpdateTierButtons()
	{
		for (int i = 0; i <= 4; i++) this->SetWidgetLoweredState(WID_APW_TIER_ALL + i, this->tier_filter == i);
	}

	void SetTab(ApTab new_tab)
	{
		this->tab = new_tab;
		this->SetWidgetLoweredState(WID_APW_TAB_MISSIONS, new_tab == ApTab::Missions);
		this->SetWidgetLoweredState(WID_APW_TAB_SHOP, new_tab == ApTab::Shop);
		this->SetWidgetLoweredState(WID_APW_TAB_STARS, new_tab == ApTab::Stars);
		this->SetWidgetLoweredState(WID_APW_TAB_RUINS, new_tab == ApTab::Ruins);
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

			ApLine header = TextLine(GetString(TIER_HEADERS[t], ApMissionsDone(tier), total), open ? TIER_COLOURS[t] : TC_GREY, ApLineStyle::Header);
			std::vector<ApLine> tier_lines;
			if (!open && t > 0) {
				auto it = _ap_state.slot_data.tier_unlock_count.find(TIER_KEYS[t - 1]);
				int needed = (it == _ap_state.slot_data.tier_unlock_count.end() ? 0 : it->second) - ApMissionsDone(TIER_KEYS[t - 1]);
				tier_lines.push_back(TextLine(GetString(STR_AP_TIER_LOCKED, needed), TC_GREY, ApLineStyle::Note));
			}

			if (open || this->show_locked) {
				for (const ApMission &m : _ap_state.slot_data.missions) {
					if (m.tier != tier) continue;
					bool done = ApIsMissionDone(m);
					if (done && !this->show_done) continue;
					std::string text = ApMissionText(m);
					if (!ContainsIgnoringCase(text, filter)) continue;

					ApProgress p = ApMissionProgress(m);
					ApLine line = TextLine(text, done ? TC_DARK_GREEN : (open ? TC_WHITE : TC_GREY));
					if (done) {
						line.right = GetString(STR_AP_MISSION_DONE);
						line.right_colour = TC_GREEN;
						line.progress = 1000;
						line.bar_colour = COLOUR_DARK_GREEN;
					} else {
						line.right = FormatNumber(std::min(p.current, p.target)) + " / " + FormatNumber(p.target);
						line.right_colour = open ? TC_LIGHT_BLUE : TC_GREY;
						line.progress = Permille(p.current, p.target);
						line.bar_colour = open ? TIER_BAR_COLOURS[t] : COLOUR_GREY;
					}
					tier_lines.push_back(std::move(line));
				}
			}
			if (!filter.empty() && std::none_of(tier_lines.begin(), tier_lines.end(), [](const ApLine &l) { return l.style == ApLineStyle::Normal; })) continue;
			lines.push_back(std::move(header));
			lines.insert(lines.end(), tier_lines.begin(), tier_lines.end());
		}
		if (lines.empty()) lines.push_back(TextLine(GetString(STR_AP_NO_MISSIONS), TC_GREY, ApLineStyle::Note));
		return lines;
	}

	std::vector<ApLine> BuildShopLines() const
	{
		std::vector<ApLine> lines;
		const auto &shop = _ap_state.slot_data.shop;
		Money cash = GetAvailableMoney(_local_company);
		lines.push_back(TextLine(GetString(STR_AP_SHOP_HELP), TC_GOLD, ApLineStyle::Note));
		for (size_t i = 0; i < shop.size(); i++) {
			if (!ApIsShopSlotVisible(i)) {
				lines.push_back(TextLine(GetString(STR_AP_SHOP_MORE_SLOTS, static_cast<int>(shop.size() - i)), TC_GREY, ApLineStyle::Note));
				break;
			}
			ApLine line;
			line.shop_index = static_cast<int>(i);
			bool bought = ApIsShopSlotBought(i);
			if (const ApScoutInfo *scout = ApGetScout(shop[i].location); scout != nullptr) {
				line.segments.push_back({scout->item_name, bought ? TC_GREY : ItemFlagsColour(scout->flags)});
				line.segments.push_back({" " + GetString(STR_AP_SHOP_FOR) + " ", TC_GREY});
				line.segments.push_back({scout->player_name, bought ? TC_GREY : KindColour(scout->for_self ? apnet::TextKind::PlayerSelf : apnet::TextKind::PlayerOther)});
			} else {
				line.segments.push_back({GetString(STR_AP_SHOP_UNSCOUTED), TC_GREY});
			}
			if (bought) {
				line.right = GetString(STR_AP_SHOP_BOUGHT);
				line.right_colour = TC_DARK_GREEN;
			} else {
				line.right = FormatMoney(shop[i].price);
				line.right_colour = cash >= Money(shop[i].price) ? TC_GREEN : TC_RED;
			}
			lines.push_back(std::move(line));
		}
		return lines;
	}

	std::vector<ApLine> BuildStarLines() const
	{
		std::vector<ApLine> lines;
		const ApStarsData &data = _ap_state.slot_data.stars;
		if (data.locations.empty()) {
			lines.push_back(TextLine(GetString(STR_AP_STARS_NONE), TC_GREY, ApLineStyle::Note));
			return lines;
		}

		ApLine header = TextLine(GetString(STR_AP_STARS_HEADER), TC_GOLD, ApLineStyle::Header);
		lines.push_back(std::move(header));
		ApLine collected = TextLine(GetString(STR_AP_STARS_COLLECTED), TC_WHITE);
		collected.right = FormatNumber(ApStarsCollected()) + " / " + FormatNumber(static_cast<int64_t>(data.locations.size()));
		collected.right_colour = TC_LIGHT_BLUE;
		collected.progress = Permille(ApStarsCollected(), static_cast<int64_t>(data.locations.size()));
		collected.bar_colour = COLOUR_YELLOW;
		lines.push_back(std::move(collected));
		ApLine on_map = TextLine(GetString(STR_AP_STARS_ON_MAP), TC_WHITE);
		on_map.right = FormatNumber(static_cast<int64_t>(_ap_state.stars.size()));
		on_map.right_colour = TC_LIGHT_BLUE;
		lines.push_back(std::move(on_map));

		static const StringID hints[] = {STR_AP_STARS_VISIBILITY_0, STR_AP_STARS_VISIBILITY_1, STR_AP_STARS_VISIBILITY_2, STR_AP_STARS_VISIBILITY_3};
		int level = std::min<int>(ApStarVisibility(), std::size(hints) - 1);
		lines.push_back(TextLine(GetString(hints[level]), TC_GREY, ApLineStyle::Note));

		if (level >= 3) {
			lines.push_back(TextLine(GetString(STR_AP_STARS_LIST_HEADER), TC_GOLD, ApLineStyle::Header));
			for (const ApStar &star : _ap_state.stars) {
				TileIndex tile{star.tile};
				const Town *town = ClosestTownFromTile(tile, UINT_MAX);
				ApLine line = TextLine(town != nullptr ? GetString(STR_AP_STARS_NEAR_TOWN, town->index) : GetString(STR_AP_STARS_SOMEWHERE), TC_YELLOW);
				line.tile = star.tile;
				line.right = fmt::format("{}, {}", TileX(tile), TileY(tile));
				line.right_colour = TC_GREY;
				lines.push_back(std::move(line));
			}
		}
		return lines;
	}

	std::vector<ApLine> BuildRuinLines() const
	{
		std::vector<ApLine> lines;
		const ApRuinsData &data = _ap_state.slot_data.ruins;
		if (data.list.empty()) {
			lines.push_back(TextLine(GetString(STR_AP_RUINS_NONE), TC_GREY, ApLineStyle::Note));
			return lines;
		}
		ApLine excavated = TextLine(GetString(STR_AP_RUINS_EXCAVATED), TC_WHITE);
		excavated.right = FormatNumber(ApRuinsExcavated()) + " / " + FormatNumber(static_cast<int64_t>(data.list.size()));
		excavated.progress = Permille(ApRuinsExcavated(), static_cast<int64_t>(data.list.size()));
		excavated.bar_colour = COLOUR_BROWN;
		lines.push_back(std::move(excavated));
		lines.push_back(TextLine(GetString(STR_AP_RUINS_HELP), TC_GREY, ApLineStyle::Note));

		for (const ApRuin &ruin : _ap_state.ruins) {
			const ApRuinData *ruin_data = nullptr;
			for (const ApRuinData &d : data.list) {
				if (d.location == ruin.location) ruin_data = &d;
			}
			if (ruin_data == nullptr) continue;
			TileIndex tile{ruin.tile};
			const Town *town = ClosestTownFromTile(tile, UINT_MAX);
			ApLine header = TextLine(town != nullptr ? GetString(STR_AP_RUINS_NEAR_TOWN, town->index) : GetString(STR_AP_RUINS_SOMEWHERE), TC_GOLD, ApLineStyle::Header);
			header.tile = ruin.tile;
			lines.push_back(std::move(header));
			for (size_t i = 0; i < ruin_data->cargo.size(); i++) {
				int64_t needed = ruin_data->cargo[i].second;
				int64_t delivered = i < ruin.delivered.size() ? ruin.delivered[i] : 0;
				CargoLabel label{0};
				uint32_t raw = 0;
				for (size_t c = 0; c < 4; c++) raw = (raw << 8) | static_cast<uint8_t>(c < ruin_data->cargo[i].first.size() ? ruin_data->cargo[i].first[c] : ' ');
				label = CargoLabel{raw};
				CargoType cargo = GetCargoTypeByLabel(label);
				std::string name = IsValidCargoType(cargo) ? GetString(CargoSpec::Get(cargo)->name) : ruin_data->cargo[i].first;
				bool done = delivered >= needed;
				ApLine line = TextLine(name, done ? TC_DARK_GREEN : TC_WHITE);
				line.tile = ruin.tile;
				line.right = FormatNumber(delivered) + " / " + FormatNumber(needed);
				line.right_colour = done ? TC_GREEN : TC_LIGHT_BLUE;
				line.progress = Permille(delivered, needed);
				line.bar_colour = done ? COLOUR_DARK_GREEN : COLOUR_BROWN;
				lines.push_back(std::move(line));
			}
		}
		return lines;
	}

	std::vector<ApLine> BuildGoalLines() const
	{
		std::vector<ApLine> lines;
		lines.push_back(TextLine(_ap_state.goal_reached ? GetString(STR_AP_GOAL_REACHED) : GetString(STR_AP_GOAL_HELP, Money(_ap_state.slot_data.goal.monument_cost)), _ap_state.goal_reached ? TC_GREEN : TC_GOLD, ApLineStyle::Header));
		for (const ApGoalPart &part : ApGoalProgress()) {
			bool met = part.progress.current >= part.progress.target;
			ApLine line = TextLine(part.name, met ? TC_GREEN : TC_WHITE);
			line.right = part.is_money ? FormatMoney(part.progress.current) + " / " + FormatMoney(part.progress.target)
					: FormatNumber(part.progress.current) + " / " + FormatNumber(part.progress.target);
			line.right_colour = met ? TC_GREEN : TC_ORANGE;
			line.progress = Permille(part.progress.current, part.progress.target);
			line.bar_colour = met ? COLOUR_GREEN : COLOUR_ORANGE;
			lines.push_back(std::move(line));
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
		if (lines.empty()) lines.push_back(TextLine(GetString(STR_AP_NO_MESSAGES), TC_GREY, ApLineStyle::Note));
		return lines;
	}

	/** Recompute the rows for the current tab and width. */
	void Rebuild()
	{
		const NWidgetBase *list = this->GetWidget<NWidgetBase>(WID_APW_LIST);
		this->layout_width = static_cast<int>(list->current_x) - WidgetDimensions::scaled.framerect.Horizontal();

		std::vector<ApLine> lines;
		if (!_ap_state.active && this->tab != ApTab::Messages) {
			lines.push_back(TextLine(GetString(STR_AP_NOT_IN_GAME), TC_GREY, ApLineStyle::Note));
		} else {
			switch (this->tab) {
				case ApTab::Missions: lines = this->BuildMissionLines(); break;
				case ApTab::Shop: lines = this->BuildShopLines(); break;
				case ApTab::Stars: lines = this->BuildStarLines(); break;
				case ApTab::Ruins: lines = this->BuildRuinLines(); break;
				case ApTab::Goal: lines = this->BuildGoalLines(); break;
				case ApTab::Messages: lines = this->BuildMessageLines(); break;
			}
		}

		/* The right-hand column is as wide as its widest entry, plus room for a bar when any line has one. */
		int text_width = 0;
		bool bars = false;
		for (const ApLine &line : lines) {
			if (!line.right.empty()) text_width = std::max<int>(text_width, GetStringBoundingBox(line.right).width);
			bars |= line.progress >= 0;
		}
		const int gap = WidgetDimensions::scaled.hsep_wide;
		this->right_width = text_width == 0 && !bars ? 0 : text_width + gap * 2 + (bars ? ProgressBarWidth() + gap : 0);

		this->rows = WrapLines(lines, std::max(1, this->layout_width), this->right_width);

		bool at_bottom = this->vscroll->GetPosition() + this->vscroll->GetCapacity() >= this->vscroll->GetCount();
		this->vscroll->SetCount(this->rows.size());
		if (this->tab == ApTab::Messages && this->follow_log && at_bottom) {
			this->vscroll->SetPosition(std::max<int>(0, static_cast<int>(this->rows.size()) - this->vscroll->GetCapacity()));
		}
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_APW_CAPTION) return GetString(STR_AP_WINDOW_CAPTION);
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_APW_LIST:
				resize.height = GetCharacterHeight(FS_NORMAL) + WidgetDimensions::scaled.vsep_normal;
				fill.height = resize.height;
				size.height = std::max<uint>(size.height, resize.height * 16 + padding.height);
				break;

			case WID_APW_SUMMARY:
				size.height = GetCharacterHeight(FS_NORMAL) + padding.height;
				break;
		}
	}

	void DrawSummary(const Rect &r) const
	{
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);
		int y = CentreBounds(tr.top, tr.bottom, GetCharacterHeight(FS_NORMAL));
		/* A small coloured square says at a glance whether the multiworld is listening. */
		int dot = GetCharacterHeight(FS_NORMAL) / 2;
		int dot_top = CentreBounds(tr.top, tr.bottom, dot);
		GfxFillRect(tr.left, dot_top, tr.left + dot - 1, dot_top + dot - 1, PC_BLACK);
		GfxFillRect(tr.left + 1, dot_top + 1, tr.left + dot - 2, dot_top + dot - 2, GetColourGradient(StatusColour() == TC_GREEN ? COLOUR_GREEN : StatusColour() == TC_RED ? COLOUR_RED : COLOUR_YELLOW, SHADE_LIGHTER));
		int x = DrawString(tr.left + dot + WidgetDimensions::scaled.hsep_normal, tr.right, y, GetString(STR_JUST_RAW_STRING, ApGetStatusText()), TC_BLACK);
		if (!_ap_state.active) return;

		int shop_bought = 0;
		for (size_t i = 0; i < _ap_state.slot_data.shop.size(); i++) shop_bought += ApIsShopSlotBought(i);
		std::string summary = GetString(STR_AP_SUMMARY, ApMissionsDone(), static_cast<int>(_ap_state.slot_data.missions.size()),
				shop_bought, static_cast<int>(_ap_state.slot_data.shop.size()), _ap_state.items_applied);
		DrawString(std::max(x + WidgetDimensions::scaled.hsep_wide, tr.left), tr.right, y, summary, TC_BLACK, SA_RIGHT);
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_APW_SUMMARY) {
			this->DrawSummary(r);
			return;
		}
		if (widget != WID_APW_LIST) return;

		/* A black background keeps the light Archipelago text colours readable. */
		GfxFillRect(r.Shrink(WidgetDimensions::scaled.bevel), PC_BLACK);
		Rect tr = r.Shrink(WidgetDimensions::scaled.framerect);
		const int line_height = this->resize.step_height;
		const int text_offset = (line_height - GetCharacterHeight(FS_NORMAL)) / 2;
		const int gap = WidgetDimensions::scaled.hsep_wide;
		const int bar_width = ProgressBarWidth();
		const int bar_height = std::max(2, GetCharacterHeight(FS_NORMAL) / 3);

		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			const ApRow &row = *it;
			int y = tr.top + text_offset;
			int right_edge = tr.right;

			if (row.first && (!row.right.empty() || row.progress >= 0)) {
				/* Right-hand column: the number, and to its left a bar showing how far along it is. */
				int text_left = tr.right - (this->right_width - gap - (row.progress >= 0 ? bar_width + gap : 0));
				if (!row.right.empty()) DrawString(text_left, tr.right, y, row.right, row.right_colour, SA_RIGHT);
				if (row.progress >= 0) {
					int bar_right = text_left - gap;
					int bar_left = bar_right - bar_width;
					int bar_top = tr.top + (line_height - bar_height) / 2;
					GfxFillRect(bar_left, bar_top, bar_right, bar_top + bar_height - 1, PC_DARK_GREY);
					int fill = (bar_right - bar_left) * row.progress / 1000;
					if (fill > 0) GfxFillRect(bar_left, bar_top, bar_left + fill, bar_top + bar_height - 1, GetColourGradient(row.bar_colour, SHADE_LIGHTER));
				}
				right_edge = tr.right - this->right_width;
			}

			int x_offset = row.style == ApLineStyle::Normal && this->tab != ApTab::Messages ? WidgetDimensions::scaled.hsep_indent : 0;
			int text_end = tr.left;
			for (const ApRowPiece &piece : row.pieces) {
				text_end = DrawString(tr.left + x_offset + piece.x, right_edge, y, piece.text, piece.colour);
			}
			if (row.style == ApLineStyle::Header && row.first) {
				/* A rule after the title separates the sections. */
				int rule_y = tr.top + line_height / 2;
				if (text_end + gap < tr.right) GfxFillRect(text_end + gap, rule_y, tr.right, rule_y, PC_DARK_GREY);
			}
			tr.top += line_height;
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
			case WID_APW_TAB_STARS: this->SetTab(ApTab::Stars); break;
			case WID_APW_TAB_RUINS: this->SetTab(ApTab::Ruins); break;
			case WID_APW_TAB_GOAL: this->SetTab(ApTab::Goal); break;
			case WID_APW_TAB_MESSAGES: this->SetTab(ApTab::Messages); break;
			case WID_APW_TAB_CONNECTION: ShowApConnectWindow(); break;

			case WID_APW_TIER_ALL: case WID_APW_TIER_EASY: case WID_APW_TIER_MEDIUM: case WID_APW_TIER_HARD: case WID_APW_TIER_EXTREME:
				this->tier_filter = widget - WID_APW_TIER_ALL;
				this->UpdateTierButtons();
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
				auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_APW_LIST, WidgetDimensions::scaled.framerect.top);
				if (it == this->rows.end()) break;
				if (it->tile != UINT32_MAX) {
					ScrollMainWindowToTile(TileIndex{it->tile});
					break;
				}
				if (this->tab != ApTab::Shop || it->shop_index < 0) break;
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
		this->SetWidgetDirty(WID_APW_SUMMARY);
		this->Rebuild();
	}

	/** Progress and money change continuously while the game runs, so keep the numbers fresh. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(1), [this](auto) {
		if (this->tab != ApTab::Messages) this->Rebuild();
		this->SetWidgetDirty(WID_APW_SUMMARY);
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_ap_window_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, COLOUR_BROWN),
		NWidget(WWT_CAPTION, COLOUR_BROWN, WID_APW_CAPTION),
		NWidget(WWT_SHADEBOX, COLOUR_BROWN),
		NWidget(WWT_DEFSIZEBOX, COLOUR_BROWN),
		NWidget(WWT_STICKYBOX, COLOUR_BROWN),
	EndContainer(),
	NWidget(WWT_PANEL, COLOUR_BROWN),
		NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize), SetPadding(WidgetDimensions::unscaled.framerect), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_MISSIONS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_MISSIONS, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_SHOP), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_SHOP, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_STARS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_STARS, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_RUINS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_RUINS, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_GOAL), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_GOAL, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_MESSAGES), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_MESSAGES, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, COLOUR_BROWN, WID_APW_TAB_CONNECTION), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_CONNECTION, STR_AP_TAB_TOOLTIP),
		EndContainer(),
		NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_TOP_SELECTION),
			NWidget(NWID_VERTICAL), SetPadding(0, WidgetDimensions::unscaled.framerect.right, WidgetDimensions::unscaled.framerect.bottom, WidgetDimensions::unscaled.framerect.left), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
				NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
					NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_TIER_ALL), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TIER_ALL, STR_AP_TIER_TOOLTIP),
					NWidget(WWT_TEXTBTN, COLOUR_GREEN, WID_APW_TIER_EASY), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TIER_EASY, STR_AP_TIER_TOOLTIP),
					NWidget(WWT_TEXTBTN, COLOUR_YELLOW, WID_APW_TIER_MEDIUM), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TIER_MEDIUM, STR_AP_TIER_TOOLTIP),
					NWidget(WWT_TEXTBTN, COLOUR_ORANGE, WID_APW_TIER_HARD), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TIER_HARD, STR_AP_TIER_TOOLTIP),
					NWidget(WWT_TEXTBTN, COLOUR_RED, WID_APW_TIER_EXTREME), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TIER_EXTREME, STR_AP_TIER_TOOLTIP),
				EndContainer(),
				NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
					NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APW_FILTER), SetMinimalSize(120, 0), SetFill(1, 0), SetResize(1, 0),
							SetStringTip(STR_AP_FILTER_OSKTITLE, STR_AP_FILTER_TOOLTIP),
					NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_SHOW_DONE), SetFill(0, 1), SetStringTip(STR_AP_SHOW_DONE, STR_AP_SHOW_DONE_TOOLTIP),
					NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_SHOW_LOCKED), SetFill(0, 1), SetStringTip(STR_AP_SHOW_LOCKED, STR_AP_SHOW_LOCKED_TOOLTIP),
				EndContainer(),
			EndContainer(),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_INSET, COLOUR_BROWN, WID_APW_LIST), SetMinimalSize(460, 0), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_APW_SCROLLBAR), SetToolTip(STR_AP_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, COLOUR_BROWN, WID_APW_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_BOTTOM_SELECTION),
		NWidget(WWT_PANEL, COLOUR_BROWN),
			NWidget(NWID_HORIZONTAL), SetPadding(WidgetDimensions::unscaled.framerect), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
				NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APW_CHAT), SetMinimalSize(120, 0), SetFill(1, 0), SetResize(1, 0),
						SetStringTip(STR_AP_CHAT_OSKTITLE, STR_AP_CHAT_TOOLTIP),
				NWidget(WWT_PUSHTXTBTN, COLOUR_BROWN, WID_APW_SEND), SetFill(0, 1), SetStringTip(STR_AP_SEND, STR_AP_SEND_TOOLTIP),
			EndContainer(),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, COLOUR_BROWN, WID_APW_SUMMARY), SetFill(1, 0), SetResize(1, 0), EndContainer(),
		NWidget(WWT_RESIZEBOX, COLOUR_BROWN),
	EndContainer(),
};

static WindowDesc _ap_window_desc(
	WDP_AUTO, "archipelago", 560, 360,
	WC_ARCHIPELAGO, WC_NONE,
	{},
	_nested_ap_window_widgets
);

void ShowApWindow(int tab)
{
	if (_game_mode != GM_NORMAL || tab == 6) {
		ShowApConnectWindow();
		return;
	}
	ApWindow *w = AllocateWindowDescFront<ApWindow>(_ap_window_desc, 0);
	if (w == nullptr) w = dynamic_cast<ApWindow *>(FindWindowById(WC_ARCHIPELAGO, 0));
	if (w != nullptr && tab >= 0 && tab <= static_cast<int>(ApTab::Messages)) w->SetTab(static_cast<ApTab>(tab));
}

bool ApOnRuinTileClicked(TileIndex tile)
{
	if (!ApIsRuinTile(tile)) return false;
	ShowApWindow(static_cast<int>(ApTab::Ruins));
	return true;
}

void ApInvalidateWindows()
{
	InvalidateWindowData(WC_ARCHIPELAGO, 0);
	InvalidateWindowData(WC_ARCHIPELAGO_CONNECT, 0);
}
