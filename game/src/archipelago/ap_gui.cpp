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
#include "ap_company.h"
#include "ap_contracts.h"
#include "ap_session.h"
#include "ap_ruins.h"
#include "ap_stars.h"
#include "ap_state.h"
#include "../cargotype.h"
#include "../company_func.h"
#include "../core/geometry_func.hpp"
#include "../error.h"
#include "../gfx_func.h"
#include "../gui.h"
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
#include <set>

#include "../safeguards.h"

/* -------------------------------------------------------------------------------- */
/* Colours                                                                           */
/* -------------------------------------------------------------------------------- */

/**
 * The colour for a kind of message text in this window.
 *
 * These are the game's text colours closest to the Archipelago text client's colours, matching the chat box.
 */
static TextColour KindColour(apnet::TextKind kind)
{
	using apnet::TextKind;
	switch (kind) {
		case TextKind::PlayerSelf: return TC_AP_MAGENTA;
		case TextKind::PlayerOther: return TC_YELLOW;
		case TextKind::ItemProgression: return TC_PURPLE;
		case TextKind::ItemUseful: return TC_BLUE;
		case TextKind::ItemTrap: return TC_RED;
		case TextKind::ItemFiller: return TC_LIGHT_BLUE;
		case TextKind::Location: return TC_GREEN;
		case TextKind::Entrance: return TC_BLUE;
		default: return TC_BLACK;
	}
}

/** Text for things that are unavailable or done with. */
static TextColour DimColour()
{
	return TC_SILVER;
}

/** Text for things that are finished or unlocked. */
static TextColour DoneColour()
{
	return TC_DARK_GREEN;
}

static TextColour ItemFlagsColour(unsigned flags)
{
	if (flags & apnet::ITEM_FLAG_PROGRESSION) return KindColour(apnet::TextKind::ItemProgression);
	if (flags & apnet::ITEM_FLAG_TRAP) return KindColour(apnet::TextKind::ItemTrap);
	if (flags & apnet::ITEM_FLAG_USEFUL) return KindColour(apnet::TextKind::ItemUseful);
	return KindColour(apnet::TextKind::ItemFiller);
}

/** The name of an item's classification, as shown when hovering it. */
static StringID ItemFlagsClass(unsigned flags)
{
	bool progression = (flags & apnet::ITEM_FLAG_PROGRESSION) != 0;
	bool useful = (flags & apnet::ITEM_FLAG_USEFUL) != 0;
	if (progression && useful) return STR_AP_ITEM_CLASS_PROGRESSION_USEFUL;
	if (progression) return STR_AP_ITEM_CLASS_PROGRESSION;
	if (flags & apnet::ITEM_FLAG_TRAP) return STR_AP_ITEM_CLASS_TRAP;
	if (useful) return STR_AP_ITEM_CLASS_USEFUL;
	return STR_AP_ITEM_CLASS_FILLER;
}
/* -------------------------------------------------------------------------------- */
/* Text layout                                                                       */
/* -------------------------------------------------------------------------------- */

/** A run of text in one colour. */
struct ApSegment {
	std::string text;
	TextColour colour;
	uint32_t tile = UINT32_MAX; ///< Map tile the text names, scrolled to when the text is clicked.
};

/** What kind of row a logical line is drawn as. */
enum class ApLineStyle : uint8_t {
	Normal,
	Header, ///< A section title with a rule after it.
	Note, ///< Explanatory text, indented less and never clickable.
	Detail, ///< Belongs to the line above it: indented further, with its progress bar in front of the text.
};

/** One logical line before wrapping. */
struct ApLine {
	std::vector<ApSegment> segments;
	ApLineStyle style = ApLineStyle::Normal;
	std::string right; ///< Text in the right-hand column, shown on the line's first row.
	TextColour right_colour = TC_BLACK;
	int progress = -1; ///< Progress bar fill in permille, or -1 for no bar.
	Colours bar_colour = COLOUR_GREEN;
	int shop_index = -1;
	int64_t location = -1; ///< Contract or shop slot the line shows, which can be selected and hidden.
	int offer_round = -1; ///< Round of the contract on offer that the line shows, which can be chosen.
	int offer = -1; ///< Position of that contract among the offers of its round.
	uint32_t tile = UINT32_MAX; ///< Map tile the line points at, scrolled to when the line is clicked.
	bool selected = false; ///< Whether the line is the selected one, drawn highlighted.
	std::string tooltip; ///< Text shown when hovering the line, if any.
};

/** How far lines of a style are drawn from the left edge of the list, not counting a progress bar. */
static int LineIndent(ApLineStyle style)
{
	switch (style) {
		case ApLineStyle::Normal: return WidgetDimensions::scaled.hsep_indent;
		case ApLineStyle::Detail: return WidgetDimensions::scaled.hsep_indent * 3;
		default: return 0;
	}
}

/** A logical line consisting of one run of text. */
static ApLine TextLine(std::string text, TextColour colour, ApLineStyle style = ApLineStyle::Normal)
{
	ApLine line;
	line.segments.push_back({std::move(text), colour});
	line.style = style;
	return line;
}

/** A line that starts with a contract's name and says what has to be done, with the places it names being clickable. */
static ApLine ContractLine(size_t round, size_t offer, TextColour name_colour, TextColour text_colour)
{
	const ApContract &contract = ApGetOfferedContract(round, offer);
	ApLine line = TextLine(ApContractName(contract), name_colour);
	line.segments.push_back({": " + ApContractDescription(round, offer), text_colour});
	bool first = true;
	for (const ApContractPlace &place : ApContractPlaces(round, offer)) {
		line.segments.push_back({first ? " " : ", ", text_colour});
		line.segments.push_back({place.name, TC_ORANGE, place.tile.base()});
		first = false;
	}
	/* The industries a contract needs can be missing until the map has a town big enough for them. */
	if (first && (contract.kind == "service_from" || contract.kind == "service_to")) {
		line.segments.push_back({" " + GetString(STR_AP_CONTRACTS_NO_PLACES), TC_RED});
	}
	return line;
}

/** A piece of a wrapped row, already positioned. */
struct ApRowPiece {
	int x;
	std::string text;
	TextColour colour;
	uint32_t tile = UINT32_MAX; ///< Map tile the text names, scrolled to when the text is clicked.
};

/** One row on screen. */
struct ApRow {
	std::vector<ApRowPiece> pieces;
	ApLineStyle style = ApLineStyle::Normal;
	std::string right; ///< Only set on the first row of a logical line.
	TextColour right_colour = TC_BLACK;
	int progress = -1;
	Colours bar_colour = COLOUR_GREEN;
	int shop_index = -1;
	int64_t location = -1;
	int offer_round = -1;
	int offer = -1;
	uint32_t tile = UINT32_MAX;
	bool selected = false;
	std::string tooltip;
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
		bool has_right = line.style != ApLineStyle::Detail && (!line.right.empty() || line.progress >= 0);
		int limit = std::max(indent * 2, has_right ? width - right_width : width);
		/* Indented lines have less room, and a bar in front of the text takes some more. */
		int taken = LineIndent(line.style);
		if (line.style == ApLineStyle::Detail && line.progress >= 0) taken += ProgressBarWidth() + WidgetDimensions::scaled.hsep_wide;
		limit = std::max(indent * 2, limit - taken);

		ApRow row;
		row.style = line.style;
		row.right = line.right;
		row.right_colour = line.right_colour;
		row.progress = line.progress;
		row.bar_colour = line.bar_colour;
		row.shop_index = line.shop_index;
		row.location = line.location;
		row.offer_round = line.offer_round;
		row.offer = line.offer;
		row.tile = line.tile;
		row.selected = line.selected;
		row.tooltip = line.tooltip;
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
					row.location = line.location;
					row.offer_round = line.offer_round;
					row.offer = line.offer;
					row.tile = line.tile;
					row.selected = line.selected;
					row.tooltip = line.tooltip;
					row.first = false;
					if (line.style == ApLineStyle::Detail) row.progress = line.progress;
					x = indent;
				}
				if (!row.pieces.empty() && row.pieces.back().colour == segment.colour && row.pieces.back().tile == segment.tile) {
					row.pieces.back().text += word;
				} else {
					row.pieces.push_back({x, word, segment.colour, segment.tile});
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
	WID_APC_ONLY_OWN_MESSAGES,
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
			case WID_APC_ONLY_OWN_MESSAGES: {
				ApConnectionSettings &settings = ApGetConnectionSettings();
				settings.only_own_messages = !settings.only_own_messages;
				ApSaveConnectionSettings();
				this->InvalidateData();
				break;
			}
		}
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		this->SetWidgetLoweredState(WID_APC_ONLY_OWN_MESSAGES, ApGetConnectionSettings().only_own_messages);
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
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APC_ONLY_OWN_MESSAGES), SetFill(1, 0), SetStringTip(STR_AP_ONLY_OWN_MESSAGES, STR_AP_ONLY_OWN_MESSAGES_TOOLTIP),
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
	WID_APW_TAB_CONTRACTS,
	WID_APW_TAB_SHOP,
	WID_APW_TAB_CARGO_SEL,
	WID_APW_TAB_CARGO,
	WID_APW_TAB_STARS_SEL,
	WID_APW_TAB_STARS,
	WID_APW_TAB_RUINS_SEL,
	WID_APW_TAB_RUINS,
	WID_APW_TAB_GOAL,
	WID_APW_TAB_CONNECTION,
	WID_APW_TOP_SELECTION,
	WID_APW_FILTER,
	WID_APW_SHOW_DONE,
	WID_APW_LIST,
	WID_APW_SCROLLBAR,
	WID_APW_BOTTOM_SELECTION,
	WID_APW_BUY_SELECTION,
	WID_APW_BUY,
	WID_APW_ACCEPT_SELECTION,
	WID_APW_ACCEPT,
	WID_APW_HIDE,
	WID_APW_SHOW_HIDDEN,
	WID_APW_SUMMARY,
};

/** What the main window is showing. */
enum class ApTab : uint8_t {
	Contracts,
	Shop,
	Stars,
	Ruins,
	Goal,
	Cargo,
};

/** Progress bar colours while working on each tier of a contract. */
static const Colours TIER_BAR_COLOURS[] = {COLOUR_GREEN, COLOUR_YELLOW, COLOUR_RED};

struct ApWindow : Window {
	ApTab tab = ApTab::Contracts;
	QueryString filter_editbox{256, 64};
	Scrollbar *vscroll = nullptr;
	std::vector<ApRow> rows;
	int layout_width = 0;
	int right_width = 0; ///< Width of the right-hand column, including the progress bar.
	int selected_shop = -1; ///< Shop slot selected for buying, or -1.
	int64_t selected_contract = -1; ///< Location of the first tier of the selected contract, or -1.
	int choosing_round = -1; ///< Round that the chosen offers belong to, or -1.
	std::set<int> chosen; ///< Positions of the offers chosen so far.
	bool show_hidden_contracts = false;
	bool show_hidden_shop = false;

	ApWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_APW_SCROLLBAR);
		this->FinishInitNested(number);
		this->querystrings[WID_APW_FILTER] = &this->filter_editbox;
		this->filter_editbox.cancel_button = QueryString::ACTION_CLEAR;
		this->SetWidgetLoweredState(WID_APW_SHOW_DONE, ApGetConnectionSettings().show_done);
		this->SetTab(ApTab::Contracts);
	}

	/** Whether a tab has anything to show in this seed. */
	static bool IsTabAvailable(ApTab tab)
	{
		const ApSlotData &data = _ap_state.slot_data;
		switch (tab) {
			case ApTab::Cargo: return _ap_state.active;
			case ApTab::Stars: return _ap_state.active && !data.stars.locations.empty();
			case ApTab::Ruins: return _ap_state.active && !data.ruins.list.empty();
			default: return true;
		}
	}

	/** Show only the tabs the seed uses; returns whether that changed anything. */
	bool UpdateTabVisibility()
	{
		bool changed = false;
		const std::pair<WidgetID, ApTab> optional_tabs[] = {
			{WID_APW_TAB_CARGO_SEL, ApTab::Cargo}, {WID_APW_TAB_STARS_SEL, ApTab::Stars}, {WID_APW_TAB_RUINS_SEL, ApTab::Ruins},
		};
		for (const auto &[selection, tab] : optional_tabs) {
			int plane = IsTabAvailable(tab) ? 0 : SZSP_NONE;
			NWidgetStacked *stack = this->GetWidget<NWidgetStacked>(selection);
			if (stack->shown_plane != plane) {
				stack->SetDisplayedPlane(plane);
				changed = true;
			}
		}
		return changed;
	}

	void SetTab(ApTab new_tab)
	{
		this->UpdateTabVisibility();
		if (!IsTabAvailable(new_tab)) new_tab = ApTab::Contracts;
		this->tab = new_tab;
		this->selected_shop = -1;
		this->selected_contract = -1;
		this->SetWidgetLoweredState(WID_APW_TAB_CONTRACTS, new_tab == ApTab::Contracts);
		this->SetWidgetLoweredState(WID_APW_TAB_SHOP, new_tab == ApTab::Shop);
		this->SetWidgetLoweredState(WID_APW_TAB_CARGO, new_tab == ApTab::Cargo);
		this->SetWidgetLoweredState(WID_APW_TAB_STARS, new_tab == ApTab::Stars);
		this->SetWidgetLoweredState(WID_APW_TAB_RUINS, new_tab == ApTab::Ruins);
		this->SetWidgetLoweredState(WID_APW_TAB_GOAL, new_tab == ApTab::Goal);
		this->GetWidget<NWidgetStacked>(WID_APW_TOP_SELECTION)->SetDisplayedPlane(new_tab == ApTab::Contracts ? 0 : SZSP_HORIZONTAL);
		bool hideable = new_tab == ApTab::Contracts || new_tab == ApTab::Shop;
		this->GetWidget<NWidgetStacked>(WID_APW_BOTTOM_SELECTION)->SetDisplayedPlane(hideable ? 0 : SZSP_HORIZONTAL);
		this->GetWidget<NWidgetStacked>(WID_APW_BUY_SELECTION)->SetDisplayedPlane(new_tab == ApTab::Shop ? 0 : SZSP_NONE);
		this->GetWidget<NWidgetStacked>(WID_APW_ACCEPT_SELECTION)->SetDisplayedPlane(new_tab == ApTab::Contracts && RoundToChoose() >= 0 ? 0 : SZSP_NONE);
		this->SetWidgetLoweredState(WID_APW_SHOW_HIDDEN, this->ShowHidden());
		this->ReInit();
		this->Rebuild();
		this->vscroll->SetPosition(0);
	}

	/** The first open round whose contracts the player still has to choose, or -1. */
	static int RoundToChoose()
	{
		if (!_ap_state.active) return -1;
		for (size_t round = 0; round < _ap_state.rounds.size(); round++) {
			if (!ApIsRoundAccepted(round)) return static_cast<int>(round);
		}
		return -1;
	}

	/** Whether a line contains the text the player is looking for. */
	bool MatchesFilter(const ApLine &line) const
	{
		std::string text;
		for (const ApSegment &segment : line.segments) text += segment.text;
		return ContainsIgnoringCase(text, std::string{this->filter_editbox.text.GetText()});
	}

	/** The contracts on offer in a round, with what is missing for the ones that are not possible yet. */
	void AddOfferLines(std::vector<ApLine> &lines, size_t round) const
	{
		lines.push_back(TextLine(GetString(STR_AP_CONTRACTS_CHOOSE, static_cast<int>(AP_CONTRACT_PICKS)), DimColour(), ApLineStyle::Note));
		ApUnlockCount unlocks = ApRoundUnlocks(round);
		if (unlocks.found < unlocks.expected) {
			lines.push_back(TextLine(GetString(STR_AP_CONTRACTS_EARLY, unlocks.found, unlocks.expected), TC_ORANGE, ApLineStyle::Note));
		}
		for (size_t offer = 0; offer < _ap_state.rounds[round].offers.size(); offer++) {
			const ApContract &contract = ApGetOfferedContract(round, offer);
			std::vector<std::string> missing = ApContractMissingItems(contract);
			bool chosen = this->choosing_round == static_cast<int>(round) && this->chosen.contains(static_cast<int>(offer));
			ApLine line = ContractLine(round, offer, missing.empty() ? DoneColour() : TC_RED, TC_BLACK);
			if (chosen) line.segments.insert(line.segments.begin(), {GetString(STR_AP_CONTRACTS_CHOSEN) + " ", TC_WHITE});
			if (!missing.empty()) {
				std::string items;
				for (const std::string &item : missing) items += (items.empty() ? "" : ", ") + item;
				line.segments.push_back({" " + GetString(STR_AP_CONTRACTS_NEEDS, items), TC_RED});
			}
			if (!this->MatchesFilter(line)) continue;
			std::array<int64_t, 3> targets = ApContractTargets(round, offer);
			ApLine amounts = TextLine(GetString(STR_AP_CONTRACTS_TIERS_TOOLTIP, ApContractAmountText(contract, targets[0]), ApContractAmountText(contract, targets[1]), ApContractAmountText(contract, targets[2])), TC_BLACK, ApLineStyle::Detail);
			for (ApLine *l : {&line, &amounts}) {
				l->offer_round = static_cast<int>(round);
				l->offer = static_cast<int>(offer);
				l->selected = chosen;
			}
			lines.push_back(std::move(line));
			lines.push_back(std::move(amounts));
		}
	}

	/** The contracts the player has accepted in a round. */
	void AddAcceptedLines(std::vector<ApLine> &lines, size_t round) const
	{
		const ApRoundState &state = _ap_state.rounds[round];
		for (size_t pick = 0; pick < state.accepted.size(); pick++) {
			size_t offer = state.accepted[pick].offer;
			const ApContract &contract = ApGetOfferedContract(round, offer);
			size_t tier = 0;
			while (tier < 3 && ApIsTierDone(round, pick, tier)) tier++;
			bool done = tier == 3;
			if (done && !ApGetConnectionSettings().show_done) continue;
			int64_t location = _ap_state.slot_data.contracts.rounds[round].locations[pick][0];
			bool hidden = _ap_state.hidden.contains(location);
			if (hidden && !this->show_hidden_contracts) continue;

			ApLine line = ContractLine(round, offer, hidden ? DimColour() : done ? DoneColour() : TC_BROWN, hidden ? DimColour() : done ? DoneColour() : TC_BLACK);
			if (!this->MatchesFilter(line)) continue;
			std::array<int64_t, 3> targets = ApContractTargets(round, offer);
			int64_t progress = done ? 0 : std::clamp<int64_t>(ApContractProgress(round, pick), 0, targets[tier]);
			std::string text = done ? GetString(STR_AP_CONTRACT_DONE) :
					GetString(STR_AP_CONTRACTS_PROGRESS, static_cast<int>(tier + 1), ApContractAmountText(contract, progress), ApContractAmountText(contract, targets[tier]));
			ApLine status = TextLine(std::move(text), hidden ? DimColour() : done ? DoneColour() : TC_BLACK, ApLineStyle::Detail);
			status.progress = done ? 1000 : Permille(progress, targets[tier]);
			status.bar_colour = hidden ? COLOUR_GREY : done ? COLOUR_DARK_GREEN : TIER_BAR_COLOURS[tier];
			for (ApLine *l : {&line, &status}) {
				l->location = location;
				l->selected = this->selected_contract == location;
				l->tooltip = GetString(STR_AP_CONTRACTS_TIERS_TOOLTIP, ApContractAmountText(contract, targets[0]), ApContractAmountText(contract, targets[1]), ApContractAmountText(contract, targets[2]));
			}
			lines.push_back(std::move(line));
			lines.push_back(std::move(status));
		}
	}

	std::vector<ApLine> BuildContractLines() const
	{
		std::vector<ApLine> lines;
		auto add_round = [&](size_t round) {
			lines.push_back(TextLine(GetString(STR_AP_CONTRACTS_ROUND, static_cast<int>(round + 1)), TC_BLACK, ApLineStyle::Header));
			if (ApIsRoundAccepted(round)) {
				this->AddAcceptedLines(lines, round);
			} else {
				this->AddOfferLines(lines, round);
			}
		};
		/* A round that needs a decision comes first, then the rest from the newest to the oldest. */
		int choose = RoundToChoose();
		if (choose >= 0) add_round(choose);
		for (size_t round = _ap_state.rounds.size(); round-- > 0;) {
			if (ApIsRoundAccepted(round)) add_round(round);
		}
		size_t next = _ap_state.rounds.size();
		if (next < _ap_state.slot_data.contracts.rounds.size()) {
			lines.push_back(TextLine(GetString(STR_AP_CONTRACTS_NEXT_ROUND, static_cast<int>(next + 1), ApTiersUntilRound(next)), DimColour(), ApLineStyle::Note));
		}
		return lines;
	}

	/** Choose a contract on offer, or take the choice back. */
	void ToggleOffer(int round, int offer)
	{
		if (this->choosing_round != round) {
			this->choosing_round = round;
			this->chosen.clear();
		}
		if (!this->chosen.erase(offer) && this->chosen.size() < AP_CONTRACT_PICKS) this->chosen.insert(offer);
		this->Rebuild();
	}

	std::vector<ApLine> BuildShopLines() const
	{
		const auto &shop = _ap_state.slot_data.shop;
		const std::string help = GetString(STR_AP_SHOP_HELP);
		std::vector<ApLine> lines;
		ApLine header = TextLine(GetString(STR_AP_SHOP_HEADER_SHOP), TC_BLACK, ApLineStyle::Header);
		header.tooltip = help;
		lines.push_back(std::move(header));
		/* Bought items get their own section at the bottom so the list opens on what can still be bought. */
		std::vector<ApLine> bought_lines;
		for (size_t i = 0; i < shop.size(); i++) {
			if (!ApIsShopSlotVisible(i)) {
				ApLine more = TextLine(GetString(STR_AP_SHOP_MORE_SLOTS, static_cast<int>(shop.size() - i)), DimColour(), ApLineStyle::Note);
				more.tooltip = help;
				lines.push_back(std::move(more));
				break;
			}
			bool hidden = _ap_state.hidden.contains(shop[i].location);
			if (hidden && !this->show_hidden_shop) continue;
			ApLine line;
			line.shop_index = static_cast<int>(i);
			line.location = shop[i].location;
			bool bought = ApIsShopSlotBought(i);
			bool grey = bought || hidden;
			if (const ApScoutInfo *scout = ApGetScout(shop[i].location); scout != nullptr) {
				line.segments.push_back({scout->item_name, grey ? DimColour() : ItemFlagsColour(scout->flags)});
				line.segments.push_back({" " + GetString(STR_AP_SHOP_FOR) + " ", grey ? DimColour() : TC_BLACK});
				line.segments.push_back({scout->player_name, grey ? DimColour() : KindColour(scout->for_self ? apnet::TextKind::PlayerSelf : apnet::TextKind::PlayerOther)});
				line.tooltip = GetString(STR_AP_ITEM_CLASS, ItemFlagsClass(scout->flags));
			} else {
				line.segments.push_back({GetString(STR_AP_SHOP_UNSCOUTED), DimColour()});
			}
			line.selected = this->selected_shop == static_cast<int>(i);
			if (bought) {
				bought_lines.push_back(std::move(line));
			} else {
				line.right = FormatMoney(shop[i].price);
				line.right_colour = hidden ? DimColour() : TC_YELLOW;
				lines.push_back(std::move(line));
			}
		}
		if (!bought_lines.empty()) {
			lines.push_back(TextLine(GetString(STR_AP_SHOP_HEADER_BOUGHT), TC_BLACK, ApLineStyle::Header));
			for (ApLine &line : bought_lines) lines.push_back(std::move(line));
		}
		return lines;
	}

	std::vector<ApLine> BuildStarLines() const
	{
		std::vector<ApLine> lines;
		const ApStarsData &data = _ap_state.slot_data.stars;
		if (data.locations.empty()) {
			lines.push_back(TextLine(GetString(STR_AP_STARS_NONE), DimColour(), ApLineStyle::Note));
			return lines;
		}

		ApLine header = TextLine(GetString(STR_AP_STARS_HEADER), TC_BLACK, ApLineStyle::Header);
		lines.push_back(std::move(header));
		ApLine collected = TextLine(GetString(STR_AP_STARS_COLLECTED), TC_BLACK);
		collected.right = FormatNumber(ApStarsCollected()) + " / " + FormatNumber(static_cast<int64_t>(data.locations.size()));
		collected.progress = Permille(ApStarsCollected(), static_cast<int64_t>(data.locations.size()));
		collected.bar_colour = COLOUR_YELLOW;
		lines.push_back(std::move(collected));
		ApLine on_map = TextLine(GetString(STR_AP_STARS_ON_MAP), TC_BLACK);
		on_map.right = FormatNumber(static_cast<int64_t>(_ap_state.stars.size()));
		lines.push_back(std::move(on_map));

		static const StringID hints[] = {STR_AP_STARS_VISIBILITY_0, STR_AP_STARS_VISIBILITY_1, STR_AP_STARS_VISIBILITY_2, STR_AP_STARS_VISIBILITY_3};
		int level = std::min<int>(ApStarVisibility(), std::size(hints) - 1);
		if (data.visibility_item != 0) {
			const int max_level = static_cast<int>(std::size(hints)) - 1;
			ApLine visibility = TextLine(GetString(STR_AP_STARS_VISIBILITY_FOUND), TC_BLACK);
			visibility.right = FormatNumber(level) + " / " + FormatNumber(max_level);
			visibility.progress = Permille(level, max_level);
			visibility.bar_colour = COLOUR_YELLOW;
			lines.push_back(std::move(visibility));
		}
		lines.push_back(TextLine(GetString(hints[level]), DimColour(), ApLineStyle::Note));

		if (level >= 3) {
			lines.push_back(TextLine(GetString(STR_AP_STARS_LIST_HEADER), TC_BLACK, ApLineStyle::Header));
			for (const ApStar &star : _ap_state.stars) {
				TileIndex tile{star.tile};
				const Town *town = ClosestTownFromTile(tile, UINT_MAX);
				ApLine line = TextLine(town != nullptr ? GetString(STR_AP_STARS_NEAR_TOWN, town->index) : GetString(STR_AP_STARS_SOMEWHERE), TC_BLACK);
				line.tile = star.tile;
				line.right = fmt::format("{}, {}", TileX(tile), TileY(tile));
				line.right_colour = DimColour();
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
			lines.push_back(TextLine(GetString(STR_AP_RUINS_NONE), DimColour(), ApLineStyle::Note));
			return lines;
		}
		ApLine excavated = TextLine(GetString(STR_AP_RUINS_EXCAVATED), TC_BLACK);
		excavated.right = FormatNumber(ApRuinsExcavated()) + " / " + FormatNumber(static_cast<int64_t>(data.list.size()));
		excavated.progress = Permille(ApRuinsExcavated(), static_cast<int64_t>(data.list.size()));
		excavated.bar_colour = COLOUR_BROWN;
		lines.push_back(std::move(excavated));
		lines.push_back(TextLine(GetString(STR_AP_RUINS_HELP), DimColour(), ApLineStyle::Note));

		for (const ApRuin &ruin : _ap_state.ruins) {
			const ApRuinData *ruin_data = nullptr;
			for (const ApRuinData &d : data.list) {
				if (d.location == ruin.location) ruin_data = &d;
			}
			if (ruin_data == nullptr) continue;
			TileIndex tile{ruin.tile};
			const Town *town = ClosestTownFromTile(tile, UINT_MAX);
			ApLine header = TextLine(town != nullptr ? GetString(STR_AP_RUINS_NEAR_TOWN, town->index) : GetString(STR_AP_RUINS_SOMEWHERE), TC_BLACK, ApLineStyle::Header);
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
				ApLine line = TextLine(name, done ? DoneColour() : TC_BLACK);
				line.tile = ruin.tile;
				line.right = FormatNumber(delivered) + " / " + FormatNumber(needed);
				line.right_colour = done ? DoneColour() : TC_BLACK;
				line.progress = Permille(delivered, needed);
				line.bar_colour = done ? COLOUR_DARK_GREEN : COLOUR_BROWN;
				lines.push_back(std::move(line));
			}
		}
		return lines;
	}

	std::vector<ApLine> BuildCargoLines() const
	{
		struct Entry {
			std::string name;
			bool unlocked;
		};
		std::vector<Entry> entries;
		for (const auto &[item, label] : _ap_state.slot_data.cargo_items) {
			uint32_t raw = 0;
			for (size_t c = 0; c < 4; c++) raw = (raw << 8) | static_cast<uint8_t>(c < label.size() ? label[c] : ' ');
			CargoType cargo = GetCargoTypeByLabel(CargoLabel{raw});
			entries.push_back({IsValidCargoType(cargo) ? GetString(CargoSpec::Get(cargo)->name) : label, ApItemCount(item) > 0});
		}
		std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) { return a.name < b.name; });
		int unlocked = static_cast<int>(std::count_if(entries.begin(), entries.end(), [](const Entry &e) { return e.unlocked; }));

		std::vector<ApLine> lines;
		ApLine summary = TextLine(GetString(STR_AP_CARGO_UNLOCKED_COUNT), TC_BLACK);
		summary.right = FormatNumber(unlocked) + " / " + FormatNumber(static_cast<int64_t>(entries.size()));
		summary.progress = Permille(unlocked, static_cast<int64_t>(entries.size()));
		lines.push_back(std::move(summary));
		for (bool want_unlocked : {true, false}) {
			lines.push_back(TextLine(GetString(want_unlocked ? STR_AP_CARGO_HEADER_UNLOCKED : STR_AP_CARGO_HEADER_LOCKED), TC_BLACK, ApLineStyle::Header));
			for (const Entry &e : entries) {
				if (e.unlocked != want_unlocked) continue;
				lines.push_back(TextLine(e.name, e.unlocked ? TC_BLACK : DimColour()));
			}
		}
		return lines;
	}

	std::vector<ApLine> BuildGoalLines() const
	{
		std::vector<ApLine> lines;
		for (const ApGoalPart &part : ApGoalProgress()) {
			bool met = part.progress.current >= part.progress.target;
			ApLine line = TextLine(part.name, met ? DoneColour() : TC_BLACK);
			line.right = FormatNumber(part.progress.current) + " / " + FormatNumber(part.progress.target);
			line.tooltip = part.details;
			line.right_colour = met ? DoneColour() : TC_BLACK;
			line.progress = Permille(part.progress.current, part.progress.target);
			line.bar_colour = met ? COLOUR_GREEN : COLOUR_ORANGE;
			lines.push_back(std::move(line));
		}

		/* The monument gets a section of its own, since building it is what wins once the targets above are met. */
		const std::string help = GetString(STR_AP_GOAL_TOOLTIP, Money(_ap_state.slot_data.goal.monument_cost));
		ApLine rule = TextLine({}, TC_BLACK, ApLineStyle::Header);
		rule.tooltip = help;
		lines.push_back(std::move(rule));
		ApLine monument = TextLine(GetString(STR_AP_GOAL_FINAL), TC_BLACK);
		monument.right = GetString(_ap_state.goal_reached ? STR_AP_GOAL_YES : STR_AP_GOAL_NOT_YET);
		monument.right_colour = _ap_state.goal_reached ? TC_GREEN : TC_YELLOW;
		monument.tooltip = help;
		lines.push_back(std::move(monument));
		return lines;
	}

	/** Recompute the rows for the current tab and width. */
	void Rebuild()
	{
		const NWidgetBase *list = this->GetWidget<NWidgetBase>(WID_APW_LIST);
		this->layout_width = static_cast<int>(list->current_x) - WidgetDimensions::scaled.framerect.Horizontal();

		std::vector<ApLine> lines;
		if (!_ap_state.active) {
			lines.push_back(TextLine(GetString(STR_AP_NOT_IN_GAME), DimColour(), ApLineStyle::Note));
		} else {
			switch (this->tab) {
				case ApTab::Contracts: lines = this->BuildContractLines(); break;
				case ApTab::Shop: lines = this->BuildShopLines(); break;
				case ApTab::Stars: lines = this->BuildStarLines(); break;
				case ApTab::Ruins: lines = this->BuildRuinLines(); break;
				case ApTab::Goal: lines = this->BuildGoalLines(); break;
				case ApTab::Cargo: lines = this->BuildCargoLines(); break;
			}
		}
		this->SetWidgetDisabledState(WID_APW_BUY, !this->CanBuySelected());
		this->SetWidgetDisabledState(WID_APW_HIDE, this->SelectedLocation() < 0);
		this->SetWidgetDisabledState(WID_APW_ACCEPT, this->chosen.size() != AP_CONTRACT_PICKS || this->choosing_round != RoundToChoose());

		/* The right-hand column is as wide as its widest entry, plus room for a bar when any line has one. */
		int text_width = 0;
		bool bars = false;
		for (const ApLine &line : lines) {
			if (!line.right.empty()) text_width = std::max<int>(text_width, GetStringBoundingBox(line.right).width);
			bars |= line.progress >= 0 && line.style != ApLineStyle::Detail;
		}
		const int gap = WidgetDimensions::scaled.hsep_wide;
		this->right_width = text_width == 0 && !bars ? 0 : text_width + gap * 2 + (bars ? ProgressBarWidth() + gap : 0);

		this->rows = WrapLines(lines, std::max(1, this->layout_width), this->right_width);

		this->vscroll->SetCount(this->rows.size());
		this->SetDirty();
	}

	/** Whether the selected shop slot can be bought right now. */
	bool CanBuySelected() const
	{
		const auto &shop = _ap_state.slot_data.shop;
		if (this->selected_shop < 0 || static_cast<size_t>(this->selected_shop) >= shop.size()) return false;
		size_t index = static_cast<size_t>(this->selected_shop);
		return ApIsShopSlotVisible(index) && !ApIsShopSlotBought(index) && GetAvailableMoney(_local_company) >= Money(shop[index].price);
	}

	/** Whether hidden lines are listed on the current tab. */
	bool ShowHidden() const
	{
		return this->tab == ApTab::Shop ? this->show_hidden_shop : this->show_hidden_contracts;
	}

	/** Location of the selected contract or shop slot on the current tab, or -1. */
	int64_t SelectedLocation() const
	{
		if (this->tab == ApTab::Contracts) return this->selected_contract;
		const auto &shop = _ap_state.slot_data.shop;
		if (this->tab == ApTab::Shop && this->selected_shop >= 0 && static_cast<size_t>(this->selected_shop) < shop.size()) return shop[this->selected_shop].location;
		return -1;
	}

	/** Hide the selected contract or shop slot, or show it again when it is hidden. */
	void ToggleSelectedHidden()
	{
		int64_t location = this->SelectedLocation();
		if (location < 0) return;
		if (!_ap_state.hidden.erase(location)) _ap_state.hidden.insert(location);
		this->Rebuild();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_APW_CAPTION) return GetString(STR_AP_WINDOW_CAPTION);
		if (widget == WID_APW_HIDE) return GetString(_ap_state.hidden.contains(this->SelectedLocation()) ? STR_AP_DISPLAY : STR_AP_HIDE);
		if (widget == WID_APW_ACCEPT) return GetString(STR_AP_CONTRACTS_ACCEPT, static_cast<int>(this->chosen.size()), static_cast<int>(AP_CONTRACT_PICKS));
		if (widget == WID_APW_BUY) {
			const auto &shop = _ap_state.slot_data.shop;
			if (this->selected_shop < 0 || static_cast<size_t>(this->selected_shop) >= shop.size()) return GetString(STR_AP_SHOP_BUY_NOTHING);
			return GetString(STR_AP_SHOP_BUY, Money(shop[this->selected_shop].price));
		}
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
		std::string summary = GetString(STR_AP_SUMMARY, ApContractTiersDone(), ApContractTiersTotal(),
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

			auto draw_bar = [&](int bar_left) {
				int bar_right = bar_left + bar_width;
				int bar_top = tr.top + (line_height - bar_height) / 2;
				GfxFillRect(bar_left, bar_top, bar_right, bar_top + bar_height - 1, GREY_SCALE(12));
				int fill = bar_width * row.progress / 1000;
				if (fill > 0) GfxFillRect(bar_left, bar_top, bar_left + fill, bar_top + bar_height - 1, GetColourGradient(row.bar_colour, SHADE_LIGHTER));
			};
			int x_offset = LineIndent(row.style);
			if (row.style == ApLineStyle::Detail) {
				if (row.progress >= 0) {
					if (row.first) draw_bar(tr.left + x_offset);
					x_offset += bar_width + gap;
				}
			} else if (row.first && (!row.right.empty() || row.progress >= 0)) {
				/* Right-hand column: the number, and to its left a bar showing how far along it is. */
				int text_left = tr.right - (this->right_width - gap - (row.progress >= 0 ? bar_width + gap : 0));
				if (!row.right.empty()) DrawString(text_left, tr.right, y, row.right, row.right_colour, SA_RIGHT);
				if (row.progress >= 0) {
					draw_bar(text_left - gap - bar_width);
				}
				right_edge = tr.right - this->right_width;
			}

			int text_end = tr.left;
			for (const ApRowPiece &piece : row.pieces) {
				/* Selected lines are white like the game's own lists. */
				text_end = DrawString(tr.left + x_offset + piece.x, right_edge, y, piece.text, row.selected ? TC_WHITE : piece.colour);
			}
			if (row.style == ApLineStyle::Header && row.first) {
				/* A rule after the title separates the sections. */
				int rule_y = tr.top + line_height / 2;
				if (text_end + gap < right_edge) GfxFillRect(text_end + gap, rule_y, right_edge, rule_y, PC_DARK_GREY);
			}
			tr.top += line_height;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_APW_LIST, WidgetDimensions::scaled.framerect.Vertical());
		this->Rebuild();
	}

	/** The map tile named by the text under a point of a row, if any. */
	uint32_t PieceTileAt(const ApRow &row, int x) const
	{
		const NWidgetBase *list = this->GetWidget<NWidgetBase>(WID_APW_LIST);
		int left = list->pos_x + WidgetDimensions::scaled.framerect.left + LineIndent(row.style);
		for (const ApRowPiece &piece : row.pieces) {
			if (piece.tile == UINT32_MAX) continue;
			int piece_left = left + piece.x;
			if (x >= piece_left && x < piece_left + static_cast<int>(GetStringBoundingBox(piece.text).width)) return piece.tile;
		}
		return UINT32_MAX;
	}

	bool OnTooltip(Point pt, WidgetID widget, TooltipCloseCondition close_cond) override
	{
		if (widget != WID_APW_LIST) return false;
		auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_APW_LIST, WidgetDimensions::scaled.framerect.top);
		if (it == this->rows.end() || it->tooltip.empty()) return false;
		GuiShowTooltips(this, GetEncodedString(STR_JUST_RAW_STRING, it->tooltip), close_cond);
		return true;
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_APW_TAB_CONTRACTS: this->SetTab(ApTab::Contracts); break;
			case WID_APW_TAB_SHOP: this->SetTab(ApTab::Shop); break;
			case WID_APW_TAB_CARGO: this->SetTab(ApTab::Cargo); break;
			case WID_APW_TAB_STARS: this->SetTab(ApTab::Stars); break;
			case WID_APW_TAB_RUINS: this->SetTab(ApTab::Ruins); break;
			case WID_APW_TAB_GOAL: this->SetTab(ApTab::Goal); break;
			case WID_APW_TAB_CONNECTION: ShowApConnectWindow(); break;

			case WID_APW_SHOW_DONE: {
				ApConnectionSettings &settings = ApGetConnectionSettings();
				settings.show_done = !settings.show_done;
				ApSaveConnectionSettings();
				this->SetWidgetLoweredState(WID_APW_SHOW_DONE, settings.show_done);
				this->Rebuild();
				break;
			}

			case WID_APW_LIST: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_APW_LIST, WidgetDimensions::scaled.framerect.top);
				if (it == this->rows.end()) break;
				if (uint32_t tile = this->PieceTileAt(*it, pt.x); tile != UINT32_MAX) {
					/* Like the directory windows, a ctrl-click opens a new viewport instead. */
					if (_ctrl_pressed) {
						ShowExtraViewportWindow(TileIndex{tile});
					} else {
						ScrollMainWindowToTile(TileIndex{tile});
					}
					break;
				}
				if (it->tile != UINT32_MAX) {
					ScrollMainWindowToTile(TileIndex{it->tile});
					break;
				}
				if (it->offer >= 0) {
					this->ToggleOffer(it->offer_round, it->offer);
					break;
				}
				if (it->location < 0) break;
				if (this->tab == ApTab::Shop) {
					this->selected_shop = it->shop_index;
				} else {
					this->selected_contract = it->location;
				}
				/* Like the vehicle lists, a ctrl-click hides or shows the line straight away. */
				if (_ctrl_pressed) {
					this->ToggleSelectedHidden();
				} else {
					this->Rebuild();
				}
				this->SetWidgetDirty(WID_APW_BUY);
				this->SetWidgetDirty(WID_APW_HIDE);
				break;
			}

			case WID_APW_HIDE:
				this->ToggleSelectedHidden();
				this->SetWidgetDirty(WID_APW_HIDE);
				break;

			case WID_APW_SHOW_HIDDEN: {
				bool &show = this->tab == ApTab::Shop ? this->show_hidden_shop : this->show_hidden_contracts;
				show = !show;
				this->SetWidgetLoweredState(WID_APW_SHOW_HIDDEN, show);
				this->Rebuild();
				break;
			}

			case WID_APW_ACCEPT: {
				std::string error = ApAcceptContracts(this->choosing_round, {this->chosen.begin(), this->chosen.end()});
				if (!error.empty()) {
					ShowErrorMessage(GetEncodedString(STR_AP_CANNOT_ACCEPT), GetEncodedString(STR_JUST_RAW_STRING, error), WL_INFO);
					break;
				}
				this->choosing_round = -1;
				this->chosen.clear();
				this->SetTab(ApTab::Contracts);
				break;
			}

			case WID_APW_BUY: {
				if (this->selected_shop < 0) break;
				std::string error = ApBuyShopSlot(this->selected_shop);
				if (!error.empty()) {
					ShowErrorMessage(GetEncodedString(STR_AP_CANNOT_BUY), GetEncodedString(STR_JUST_RAW_STRING, error), WL_INFO);
				}
				this->Rebuild();
				this->SetWidgetDirty(WID_APW_BUY);
				break;
			}
		}
	}

	void OnEditboxChanged(WidgetID widget) override
	{
		if (widget == WID_APW_FILTER) this->Rebuild();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		/* Connecting to a different seed can change which tabs there are. */
		if (this->UpdateTabVisibility() || !IsTabAvailable(this->tab)) {
			this->SetTab(IsTabAvailable(this->tab) ? this->tab : ApTab::Contracts);
			return;
		}
		/* The button for accepting contracts comes and goes with the rounds. */
		bool choosing = this->tab == ApTab::Contracts && RoundToChoose() >= 0;
		if (choosing != (this->GetWidget<NWidgetStacked>(WID_APW_ACCEPT_SELECTION)->shown_plane == 0)) {
			this->SetTab(this->tab);
			return;
		}
		this->SetWidgetDirty(WID_APW_SUMMARY);
		this->Rebuild();
	}

	/** Progress and money change continuously while the game runs, so keep the numbers fresh. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(1), [this](auto) {
		this->Rebuild();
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
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_CONTRACTS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_CONTRACTS, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_SHOP), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_SHOP, STR_AP_TAB_TOOLTIP),
			NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_TAB_CARGO_SEL),
				NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_CARGO), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_CARGO, STR_AP_TAB_TOOLTIP),
			EndContainer(),
			NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_TAB_STARS_SEL),
				NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_STARS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_STARS, STR_AP_TAB_TOOLTIP),
			EndContainer(),
			NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_TAB_RUINS_SEL),
				NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_RUINS), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_RUINS, STR_AP_TAB_TOOLTIP),
			EndContainer(),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_TAB_GOAL), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_GOAL, STR_AP_TAB_TOOLTIP),
			NWidget(WWT_PUSHTXTBTN, COLOUR_BROWN, WID_APW_TAB_CONNECTION), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_TAB_CONNECTION, STR_AP_TAB_TOOLTIP),
		EndContainer(),
		NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_TOP_SELECTION),
			NWidget(NWID_VERTICAL), SetPadding(0, WidgetDimensions::unscaled.framerect.right, WidgetDimensions::unscaled.framerect.bottom, WidgetDimensions::unscaled.framerect.left), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0),
				NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_normal, 0),
					NWidget(WWT_TEXTBTN, COLOUR_GREY, WID_APW_SHOW_DONE), SetFill(0, 1), SetStringTip(STR_AP_SHOW_DONE, STR_AP_SHOW_DONE_TOOLTIP),
					NWidget(WWT_EDITBOX, COLOUR_GREY, WID_APW_FILTER), SetMinimalSize(120, 0), SetFill(1, 0), SetResize(1, 0),
							SetStringTip(STR_AP_FILTER_OSKTITLE, STR_AP_FILTER_TOOLTIP),
				EndContainer(),
			EndContainer(),
		EndContainer(),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_INSET, COLOUR_BROWN, WID_APW_LIST), SetMinimalSize(460, 0), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_APW_SCROLLBAR), EndContainer(),
		NWidget(NWID_VSCROLLBAR, COLOUR_BROWN, WID_APW_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_BOTTOM_SELECTION),
		NWidget(NWID_HORIZONTAL),
			NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_BUY_SELECTION),
				NWidget(WWT_PUSHTXTBTN, COLOUR_BROWN, WID_APW_BUY), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_AP_SHOP_BUY_TOOLTIP),
			EndContainer(),
			NWidget(NWID_SELECTION, INVALID_COLOUR, WID_APW_ACCEPT_SELECTION),
				NWidget(WWT_PUSHTXTBTN, COLOUR_BROWN, WID_APW_ACCEPT), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_AP_CONTRACTS_ACCEPT_TOOLTIP),
			EndContainer(),
			NWidget(WWT_PUSHTXTBTN, COLOUR_BROWN, WID_APW_HIDE), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_AP_HIDE_TOOLTIP),
			NWidget(WWT_TEXTBTN, COLOUR_BROWN, WID_APW_SHOW_HIDDEN), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_AP_SHOW_HIDDEN, STR_AP_SHOW_HIDDEN_TOOLTIP),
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
	if (w != nullptr && tab >= 0 && tab <= static_cast<int>(ApTab::Cargo)) w->SetTab(static_cast<ApTab>(tab));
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
