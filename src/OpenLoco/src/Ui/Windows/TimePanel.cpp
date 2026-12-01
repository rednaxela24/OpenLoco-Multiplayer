#include "Date.h"
#include "GameCommands/GameCommands.h"
#include "GameCommands/General/SetGameSpeed.h"
#include "GameCommands/General/TogglePause.h"
#include "Graphics/Colour.h"
#include "Graphics/Gfx.h"
#include "Graphics/ImageIds.h"
#include "Graphics/TextRenderer.h"
#include "Input.h"
#include "Intro.h"
#include "Localisation/FormatArguments.hpp"
#include "Localisation/StringIds.h"
#include "Network/Network.h"
#include "Objects/InterfaceSkinObject.h"
#include "Objects/ObjectManager.h"
#include "Scenario/Scenario.h"
#include "Scenario/ScenarioObjective.h"
#include "SceneManager.h"
#include "Ui.h"
#include "Ui/Dropdown.h"
#include "Ui/ToolTip.h"
#include "Ui/Widget.h"
#include "Ui/Widgets/ImageButtonWidget.h"
#include "Ui/Widgets/Wt3Widget.h"
#include "Ui/WindowManager.h"
#include "World/CompanyManager.h"
#include <OpenLoco/Platform/Platform.h>
#include <cstdio>
#include <optional>

namespace OpenLoco::Ui::Windows::TimePanel
{
    static constexpr Ui::Size kWindowSize = { 140, 27 };

    // When paused, the time panel will alternate between displaying "* paused *" and the in-game date every this many ticks.
    static constexpr auto kPausedStatusTextDuration = 30;

    namespace Widx
    {
        enum
        {
            outer_frame,
            inner_frame,
            map_chat_menu,
            date_btn,
            pause_btn,
            normal_speed_btn,
            fast_forward_btn,
            extra_fast_forward_btn,
        };
    }

    static void formatChallenge(FormatArguments& args);
    static void sendChatMessage(const char* str);

    static constexpr auto _widgets = makeWidgets(
        Widgets::Wt3Widget({ 0, 0 }, { 140, 29 }, WindowColour::primary),
        Widgets::Wt3Widget({ 2, 2 }, { 136, 25 }, WindowColour::primary),
        Widgets::ImageButton({ 113, 1 }, { 26, 26 }, WindowColour::primary),
        Widgets::ImageButton({ 2, 2 }, { 111, 12 }, WindowColour::primary, Widget::kContentNull, StringIds::tooltip_daymonthyear_challenge),
        Widgets::ImageButton({ 18, 15 }, { 20, 12 }, WindowColour::primary, ImageIds::speed_pause, StringIds::tooltip_speed_pause),
        Widgets::ImageButton({ 38, 15 }, { 20, 12 }, WindowColour::primary, ImageIds::speed_normal, StringIds::tooltip_speed_normal),
        Widgets::ImageButton({ 58, 15 }, { 20, 12 }, WindowColour::primary, ImageIds::speed_fast_forward, StringIds::tooltip_speed_fast_forward),
        Widgets::ImageButton({ 78, 15 }, { 20, 12 }, WindowColour::primary, ImageIds::speed_extra_fast_forward, StringIds::tooltip_speed_extra_fast_forward));

    static bool redrawScheduled = false; // 0x0050A004 (2nd bit)

    static const WindowEventList& getEvents();

    Window* open()
    {
        auto window = WindowManager::createWindow(
            WindowType::timeToolbar,
            { Ui::width() - kWindowSize.width, Ui::height() - kWindowSize.height },
            { kWindowSize.width, kWindowSize.height },
            Ui::WindowFlags::stickToFront | Ui::WindowFlags::transparent | Ui::WindowFlags::noBackground,
            getEvents());
        window->setWidgets(_widgets);
        window->var_854 = 0;
        window->numTicksVisible = 0;
        window->initScrollWidgets();

        auto skin = ObjectManager::get<InterfaceSkinObject>();
        if (skin != nullptr)
        {
            window->setColour(WindowColour::primary, AdvancedColour(skin->timeToolbarColour).translucent());
            window->setColour(WindowColour::secondary, AdvancedColour(skin->timeToolbarColour).translucent());
        }

        return window;
    }

    // 0x004396A4
    static void prepareDraw([[maybe_unused]] Window& window)
    {
        window.widgets[Widx::inner_frame].hidden = true;
        window.widgets[Widx::pause_btn].image = Gfx::recolour(ImageIds::speed_pause);
        window.widgets[Widx::normal_speed_btn].image = Gfx::recolour(ImageIds::speed_normal);
        window.widgets[Widx::fast_forward_btn].image = Gfx::recolour(ImageIds::speed_fast_forward);
        window.widgets[Widx::extra_fast_forward_btn].image = Gfx::recolour(ImageIds::speed_extra_fast_forward);

        if (SceneManager::isPaused())
        {
            window.widgets[Widx::pause_btn].image = Gfx::recolour(ImageIds::speed_pause_active);
        }
        else if (SceneManager::getGameSpeed() == GameSpeed::Normal)
        {
            window.widgets[Widx::normal_speed_btn].image = Gfx::recolour(ImageIds::speed_normal_active);
        }
        else if (SceneManager::getGameSpeed() == GameSpeed::FastForward)
        {
            window.widgets[Widx::fast_forward_btn].image = Gfx::recolour(ImageIds::speed_fast_forward_active);
        }
        else if (SceneManager::getGameSpeed() == GameSpeed::ExtraFastForward)
        {
            window.widgets[Widx::extra_fast_forward_btn].image = Gfx::recolour(ImageIds::speed_extra_fast_forward_active);
        }

        // Fast forward stays available in networked games. Upstream hid these two buttons
        // because a host on fast forward simply outran its clients; the host side flow
        // control in OpenLoco.cpp now holds the host back to what the slowest client can
        // actually simulate, so the speed controls are safe to offer on both sides.
        window.widgets[Widx::fast_forward_btn].hidden = false;
        window.widgets[Widx::extra_fast_forward_btn].hidden = false;

        window.widgets[Widx::pause_btn].left = 18;
        window.widgets[Widx::pause_btn].right = 37;
        window.widgets[Widx::normal_speed_btn].left = 38;
        window.widgets[Widx::normal_speed_btn].right = 57;
        window.widgets[Widx::fast_forward_btn].left = 58;
        window.widgets[Widx::fast_forward_btn].right = 77;
        window.widgets[Widx::extra_fast_forward_btn].left = 78;
        window.widgets[Widx::extra_fast_forward_btn].right = 97;
    }

    // TODO: use same list as top toolbar
    static constexpr uint32_t map_sprites_by_rotation[] = {
        InterfaceSkin::ImageIds::toolbar_menu_map_north,
        InterfaceSkin::ImageIds::toolbar_menu_map_west,
        InterfaceSkin::ImageIds::toolbar_menu_map_south,
        InterfaceSkin::ImageIds::toolbar_menu_map_east,
    };

    // 0x004397BE
    static void draw(Ui::Window& self, Gfx::DrawingContext& drawingCtx)
    {
        auto tr = Gfx::TextRenderer(drawingCtx);

        Widget& frame = self.widgets[Widx::outer_frame];
        drawingCtx.drawRect(self.x + frame.left, self.y + frame.top, frame.width(), frame.height(), enumValue(ExtColour::unk34), Gfx::RectFlags::transparent);

        // Draw widgets.
        self.draw(drawingCtx);

        drawingCtx.drawRectInset(self.x + frame.left + 1, self.y + frame.top + 1, frame.width() - 2, frame.height() - 2, self.getColour(WindowColour::secondary), Gfx::RectInsetFlags::borderInset | Gfx::RectInsetFlags::fillNone);

        FormatArguments args{};
        args.push<uint32_t>(getCurrentDay());

        // Show "* Paused *" instead of the date half the time when paused, unless the browse prompt is pausing the game.
        StringId format = StringIds::date_daymonthyear;
        if (SceneManager::isPaused() && (SceneManager::getPauseFlags() & PauseFlags::browsePrompt) == PauseFlags::none)
        {
            if (self.numTicksVisible >= kPausedStatusTextDuration)
            {
                format = StringIds::toolbar_status_paused;
            }
        }

        auto c = self.getColour(WindowColour::primary).opaque();
        if (Input::isHovering(WindowType::timeToolbar, 0, Widx::date_btn))
        {
            c = Colour::white;
        }

        {
            auto& widget = _widgets[Widx::date_btn];
            auto point = Point(self.x + widget.midX(), self.y + widget.top + 1);

            // The speed buttons now fill the lower row, so the connection status shares the
            // date line. It stays out of the way while the link is healthy and only shows
            // up briefly, but takes the line over completely as soon as something is wrong,
            // so a growing lag or a desync cannot be sat through unnoticed.
            const auto netStats = Network::getNetworkStats();
            bool showNet = false;
            char netBuffer[32]{};
            auto netColour = c;

            if (netStats.isNetworked)
            {
                if (netStats.desynced)
                {
                    std::snprintf(netBuffer, sizeof(netBuffer), "DESYNC");
                    netColour = Colour::red;
                    showNet = true;
                }
                else if (netStats.tickLag > 2)
                {
                    std::snprintf(netBuffer, sizeof(netBuffer), "%ums  +%d", netStats.rttMs, netStats.tickLag);
                    netColour = Colour::yellow;
                    showNet = true;
                }
                else
                {
                    std::snprintf(netBuffer, sizeof(netBuffer), "%ums", netStats.rttMs);

                    // While the link is healthy the latency is nice to have but not worth
                    // the date line, so it just blinks through: roughly a second and a half
                    // on at the top of every five second cycle, the rest of the time the
                    // date stays where it belongs.
                    constexpr uint32_t kNetStatusCycleMs = 5000;
                    constexpr uint32_t kNetStatusVisibleMs = 1500;
                    showNet = (Platform::getTime() % kNetStatusCycleMs) < kNetStatusVisibleMs;
                }
            }

            if (showNet)
            {
                tr.drawStringCentredRaw(point, 0, netColour, netBuffer);
            }
            else
            {
                tr.drawStringCentred(point, c, format, args);
            }
        }

        auto skin = ObjectManager::get<InterfaceSkinObject>();
        drawingCtx.drawImage(self.x + _widgets[Widx::map_chat_menu].left - 2, self.y + _widgets[Widx::map_chat_menu].top - 1, skin->img + map_sprites_by_rotation[WindowManager::getCurrentRotation()]);
    }

    // 0x004398FB
    static void onMouseUp([[maybe_unused]] Ui::Window& window, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id)
    {
        switch (widgetIndex)
        {
            case Widx::date_btn:
                // While desynced this is where the red warning sits, so that is where a player
                // will click when they notice it. Pulling a fresh world is far more use to them
                // at that moment than the news window.
                if (Network::getNetworkStats().desynced && Network::canRequestResync())
                {
                    Network::requestResync();
                    break;
                }
                MessageWindow::open();
                break;
            case Widx::pause_btn:
                GameCommands::doCommand(GameCommands::PauseGameArgs{}, GameCommands::Flags::apply);
                break;
            case Widx::normal_speed_btn:
                GameCommands::doCommand(GameCommands::SetGameSpeedArgs{ GameSpeed::Normal }, GameCommands::Flags::apply);
                break;
            case Widx::fast_forward_btn:
                GameCommands::doCommand(GameCommands::SetGameSpeedArgs{ GameSpeed::FastForward }, GameCommands::Flags::apply);
                break;
            case Widx::extra_fast_forward_btn:
                GameCommands::doCommand(GameCommands::SetGameSpeedArgs{ GameSpeed::ExtraFastForward }, GameCommands::Flags::apply);
                break;
        }
    }

    // 0x0043A67F
    // Multiplayer edition: entries of the network menu behind the map button.
    namespace NetworkMenuItem
    {
        enum : uint8_t
        {
            chat,
            map,
            chatHistory,
            jumpToPartner,
            jumpToPing,
            desyncReport,
            resync,
            count,
        };
    }

    static void mapMouseDown(Ui::Window* self, WidgetIndex_t widgetIndex)
    {
        auto skin = ObjectManager::get<InterfaceSkinObject>();

        if (SceneManager::isNetworked())
        {
            // Fixed item order (see NetworkMenuItem); entries that do not apply are greyed out
            // rather than left away, so the positions stay where the hand expects them.
            Dropdown::add(NetworkMenuItem::chat, StringIds::menu_sprite_stringid, { (uint32_t)skin->img + InterfaceSkin::ImageIds::phone, StringIds::chat_send_message });
            Dropdown::add(NetworkMenuItem::map, StringIds::menu_sprite_stringid, { (uint32_t)skin->img + map_sprites_by_rotation[WindowManager::getCurrentRotation()], StringIds::menu_map });
            // The entries without a sprite in the game data are indented like the two sprite
            // entries above, so all texts start in one column.
            Dropdown::add(NetworkMenuItem::chatHistory, StringIds::menu_icon_stringid, { StringIds::menu_chat_history });
            Dropdown::add(NetworkMenuItem::jumpToPartner, StringIds::menu_icon_stringid, { StringIds::menu_jump_to_partner });
            Dropdown::add(NetworkMenuItem::jumpToPing, StringIds::menu_icon_stringid, { StringIds::menu_jump_to_ping });
            Dropdown::add(NetworkMenuItem::desyncReport, StringIds::menu_icon_stringid, { StringIds::menu_desync_report });
            // Only a client has something to resynchronise against - the host is the authority
            // and its own world is the one everybody else is corrected towards.
            Dropdown::add(NetworkMenuItem::resync, StringIds::menu_icon_stringid, { StringIds::multiplayer_resync });
            Dropdown::showBelow(self, widgetIndex, NetworkMenuItem::count, 25, (1 << 6));
            if (!Network::hasPartnerCamera())
            {
                Dropdown::setItemDisabled(NetworkMenuItem::jumpToPartner);
            }
            if (!Network::hasMapPing())
            {
                Dropdown::setItemDisabled(NetworkMenuItem::jumpToPing);
            }
            if (!Network::canRequestResync())
            {
                Dropdown::setItemDisabled(NetworkMenuItem::resync);
            }
            Dropdown::setHighlightedItem(NetworkMenuItem::map);
        }
        else
        {
            Dropdown::add(0, StringIds::menu_sprite_stringid, { (uint32_t)skin->img + map_sprites_by_rotation[WindowManager::getCurrentRotation()], StringIds::menu_map });
            // v4.10: "Export all logs" also outside a network game - after a game has ended is
            // exactly when the logs are wanted.
            Dropdown::add(1, StringIds::menu_icon_stringid, { StringIds::menu_desync_report });
            Dropdown::showBelow(self, widgetIndex, 2, 25, (1 << 6));
            Dropdown::setHighlightedItem(0);
        }
    }

    void beginSendChatMessage(Window& self)
    {
        // In our network game the second player slot can be empty (the client has not
        // founded a company yet, or is just being resynchronised). The original code read
        // the opponent's name unconditionally and crashed the host on "Send message".
        const auto* opponent = CompanyManager::getOpponent();
        auto args = FormatArguments::common();
        if (opponent != nullptr)
        {
            args.push(opponent->name);
        }
        else
        {
            args.push(StringIds::the_other_player);
        }

        // TODO: convert this to a builder pattern, with chainable functions to set the different string ids and arguments
        TextInput::openTextInput(&self, StringIds::chat_title, StringIds::chat_instructions, StringIds::empty, Widx::map_chat_menu, args);
    }

    // 0x0043A72F
    static void mapDropdown(Window* self, [[maybe_unused]] WidgetIndex_t widgetIndex, int16_t itemIndex)
    {
        if (itemIndex == -1)
        {
            itemIndex = Dropdown::getHighlightedItem();
        }

        if (SceneManager::isNetworked())
        {
            switch (itemIndex)
            {
                case NetworkMenuItem::chat:
                    beginSendChatMessage(*self);
                    break;
                case NetworkMenuItem::map:
                    MapWindow::open();
                    break;
                case NetworkMenuItem::chatHistory:
                    ChatWindow::open();
                    break;
                case NetworkMenuItem::jumpToPartner:
                    Network::jumpToPartnerCamera();
                    break;
                case NetworkMenuItem::jumpToPing:
                    Network::jumpToLastMapPing();
                    break;
                case NetworkMenuItem::desyncReport:
                    Network::createDesyncReport();
                    break;
                case NetworkMenuItem::resync:
                    if (Network::canRequestResync())
                    {
                        Network::requestResync();
                    }
                    break;
            }
        }
        else
        {
            switch (itemIndex)
            {
                case 0:
                    MapWindow::open();
                    break;
                case 1:
                    Network::createDesyncReport();
                    break;
            }
        }
    }

    // 0x043992E
    static void onMouseDown(Ui::Window& window, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id)
    {
        switch (widgetIndex)
        {
            case Widx::map_chat_menu:
                mapMouseDown(&window, widgetIndex);
                break;
        }
    }

    // 0x439939
    static void onDropdown(Window& w, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id, int16_t item_index)
    {
        switch (widgetIndex)
        {
            case Widx::map_chat_menu:
                mapDropdown(&w, widgetIndex, item_index);
                break;
        }
    }

    // 0x00439944
    static Ui::CursorId onCursor([[maybe_unused]] Ui::Window& self, WidgetIndex_t widgetIdx, [[maybe_unused]] const WidgetId id, [[maybe_unused]] int16_t xPos, [[maybe_unused]] int16_t yPos, Ui::CursorId fallback)
    {
        switch (widgetIdx)
        {
            case Widx::date_btn:
                Ui::ToolTip::setTooltipTimeout(2000);
                break;
        }

        return fallback;
    }

    // 0x00439955
    static std::optional<FormatArguments> tooltip([[maybe_unused]] Ui::Window& window, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id)
    {
        FormatArguments args{};
        switch (widgetIndex)
        {
            case Widx::date_btn:
                formatChallenge(args);
                break;
        }
        return args;
    }

    // 0x0043995C
    static void formatChallenge(FormatArguments& args)
    {
        args.push(getCurrentDay());

        auto playerCompany = CompanyManager::get(CompanyManager::getControllingId());

        if ((playerCompany->challengeFlags & CompanyFlags::challengeCompleted) != CompanyFlags::none)
        {
            args.push(StringIds::challenge_completed);
        }
        else if ((playerCompany->challengeFlags & CompanyFlags::challengeFailed) != CompanyFlags::none)
        {
            args.push(StringIds::challenge_failed);
        }
        else if ((playerCompany->challengeFlags & CompanyFlags::challengeBeatenByOpponent) != CompanyFlags::none)
        {
            args.push(StringIds::empty);
        }
        else
        {
            args.push(StringIds::challenge_progress);
            args.push<uint16_t>(playerCompany->challengeProgress);

            if ((Scenario::getObjective().flags & Scenario::ObjectiveFlags::withinTimeLimit) != Scenario::ObjectiveFlags::none)
            {
                uint16_t monthsLeft = (Scenario::getObjective().timeLimitYears * 12 - Scenario::getObjectiveProgress().monthsInChallenge);
                uint16_t yearsLeft = monthsLeft / 12;
                monthsLeft = monthsLeft % 12;
                args.push(StringIds::challenge_time_left);
                args.push(yearsLeft);
                args.push(monthsLeft);
            }
            else
            {
                args.push(StringIds::empty);
            }
        }
    }

    // 0x00439A15
    static void textInput([[maybe_unused]] Window& w, WidgetIndex_t widgetIndex, [[maybe_unused]] const WidgetId id, const char* str)
    {
        switch (widgetIndex)
        {
            case Widx::map_chat_menu:
                sendChatMessage(str);
                break;
        }
    }

    static void sendChatMessage(const char* string)
    {
        Network::sendChatMessage(string);
    }

    void invalidateFrame()
    {
        redrawScheduled = true;
    }

    // 0x00439AD9
    static void onUpdate(Window& w)
    {
        w.var_854 += 1;
        if (w.var_854 >= 24)
        {
            w.var_854 = 0;
        }

        w.numTicksVisible += 1;
        if (w.numTicksVisible >= kPausedStatusTextDuration * 2)
        {
            w.numTicksVisible = 0;
        }

        // Determine if the text needs to be updated
        if (SceneManager::isPaused() && (SceneManager::getPauseFlags() & PauseFlags::browsePrompt) == PauseFlags::none)
        {
            if (w.numTicksVisible == 0 || w.numTicksVisible == kPausedStatusTextDuration)
            {
                redrawScheduled = true;
            }
        }

        if (redrawScheduled)
        {
            redrawScheduled = false;

            // Invalidating the inner frame widget effectively causes the entire time panel to be redrawn.
            WindowManager::invalidateWidget(WindowType::timeToolbar, 0, Widx::inner_frame);
        }
    }

    static constexpr WindowEventList kEvents = {
        .onMouseUp = onMouseUp,
        .onMouseHover = onMouseDown,
        .onMouseDown = onMouseDown,
        .onDropdown = onDropdown,
        .onUpdate = onUpdate,
        .textInput = textInput,
        .tooltip = tooltip,
        .cursor = onCursor,
        .prepareDraw = prepareDraw,
        .draw = draw,
    };

    static const WindowEventList& getEvents()
    {
        return kEvents;
    }
}
