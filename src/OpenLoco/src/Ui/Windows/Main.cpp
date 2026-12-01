#include "Config.h"
#include "Entities/EntityManager.h"
#include "Graphics/Colour.h"
#include "Graphics/Gfx.h"
#include "Graphics/TextRenderer.h"
#include "Localisation/StringIds.h"
#include "Map/Tile.h"
#include "Map/TileManager.h"
#include "Network/Network.h"
#include "Ui/Widget.h"
#include "Ui/Widgets/ViewportWidget.h"
#include "Ui/WindowManager.h"
#include "ViewportManager.h"
#include <algorithm>
#include <array>
#include <optional>

namespace OpenLoco::Ui::Windows::Main
{
    namespace widx
    {
        enum
        {
            viewport
        };
    }

    static constexpr auto _widgets = makeWidgets(
        Widgets::Viewport({ 0, 0 }, { 0, 0 }, WindowColour::primary, Widget::kContentUnk)

    );

    static const WindowEventList& getEvents();

    // 0x00438A6C, 0x0043CB9F
    void open()
    {
        const int32_t uiWidth = Ui::width();
        const int32_t uiHeight = Ui::height();

        auto window = WindowManager::createWindow(
            WindowType::main,
            { 0, 0 },
            { uiWidth, uiHeight },
            Ui::WindowFlags::stickToBack,
            getEvents());

        window->setWidgets(_widgets);
        window->widgets[widx::viewport].bottom = uiHeight;
        window->widgets[widx::viewport].right = uiWidth;

        WindowManager::setCurrentRotation(0);
        ViewportManager::create(
            window,
            0,
            { window->x, window->y },
            { window->width, window->height },
            ZoomLevel::full,
            { (World::kMapRows * World::kTileSize) / 2 - 1, (World::kMapRows * World::kTileSize) / 2 - 1, 480 });
    }

    // Multiplayer edition: the map ping marker - an outline round the pinged tile and a pin
    // above it, blinking for the first seconds so the eye finds it. Drawn straight over the
    // main view instead of being an entity: entities are game state, and this marker exists
    // on one machine only.
    namespace PingMarker
    {
        static constexpr int16_t kPinHeight = 34;
        static constexpr int16_t kHeadSize = 12;
        static constexpr uint32_t kBlinkMs = 400;
        static constexpr uint32_t kBlinkForMs = 6000;

        struct Geometry
        {
            Point ground;
            std::array<Point, 4> tile;
            Ui::Rect bounds;
            bool own;
            uint32_t ageMs;
        };

        static std::optional<Ui::Rect> _lastBounds;

        static std::optional<Geometry> get(const Ui::Window& window)
        {
            const auto marker = Network::getMapPingMarker();
            auto* viewport = window.viewports[0];
            if (!marker || viewport == nullptr)
            {
                return std::nullopt;
            }
            const World::Pos2 pos(static_cast<coord_t>(marker->x), static_cast<coord_t>(marker->y));
            if (!World::drawableCoords(pos))
            {
                return std::nullopt;
            }
            const auto heights = World::TileManager::getHeight(pos);
            const auto z = std::max(heights.landHeight, heights.waterHeight);
            const auto rotation = viewport->getRotation();
            const auto toUi = [&](const World::Pos2& p) {
                return viewport->viewportToScreen(World::gameToScreen(World::Pos3(p.x, p.y, z), rotation));
            };
            const World::Pos2 origin(pos.x & ~(World::kTileSize - 1), pos.y & ~(World::kTileSize - 1));

            const auto ground = toUi(pos);
            const std::array<Point, 4> tile = {
                toUi(origin),
                toUi(origin + World::Pos2(World::kTileSize, 0)),
                toUi(origin + World::Pos2(World::kTileSize, World::kTileSize)),
                toUi(origin + World::Pos2(0, World::kTileSize)),
            };
            // Wide enough for the label above the pin.
            int32_t left = ground.x - 48;
            int32_t right = ground.x + 48;
            int32_t top = ground.y - kPinHeight - kHeadSize - 14;
            int32_t bottom = ground.y + 2;
            for (const auto& corner : tile)
            {
                left = std::min<int32_t>(left, corner.x - 2);
                right = std::max<int32_t>(right, corner.x + 2);
                top = std::min<int32_t>(top, corner.y - 2);
                bottom = std::max<int32_t>(bottom, corner.y + 3);
            }
            return Geometry{ ground, tile, Ui::Rect::fromLTRB(left, top, right, bottom), marker->own, marker->ageMs };
        }

        static void draw(const Ui::Window& window, Gfx::DrawingContext& drawingCtx)
        {
            const auto g = get(window);
            if (!g || !window.viewports[0]->containsUi(g->ground))
            {
                return;
            }
            const bool lit = g->ageMs > kBlinkForMs || (g->ageMs / kBlinkMs) % 2 == 0;
            // The partner's ping is the one that matters, so it gets the loud colour.
            const auto colour = g->own ? Colour::white : Colour::yellow;
            const auto bright = Colours::getShade(colour, lit ? 9 : 5);
            const auto dark = Colours::getShade(Colour::black, 0);

            for (int i = 0; i < 4; i++)
            {
                const auto& a = g->tile[i];
                const auto& b = g->tile[(i + 1) % 4];
                drawingCtx.drawLine(a, b, bright);
                drawingCtx.drawLine(a + Point(0, 1), b + Point(0, 1), bright);
            }

            const auto& ground = g->ground;
            const int16_t headTop = static_cast<int16_t>(ground.y - kPinHeight - kHeadSize);
            drawingCtx.drawLine(ground, Point(ground.x, headTop + kHeadSize), dark);
            drawingCtx.drawLine(ground + Point(1, 0), Point(ground.x + 1, headTop + kHeadSize), bright);
            // drawRect fills too, so: a dark square one pixel larger, the bright head inside it.
            drawingCtx.fillRect(ground.x - kHeadSize / 2 - 1, headTop - 1, ground.x + kHeadSize / 2 + 1, headTop + kHeadSize + 1, dark, Gfx::RectFlags::none);
            drawingCtx.fillRect(ground.x - kHeadSize / 2, headTop, ground.x + kHeadSize / 2, headTop + kHeadSize, bright, Gfx::RectFlags::none);

            auto tr = Gfx::TextRenderer(drawingCtx);
            tr.drawStringCentred(Point(ground.x, headTop - 12), AdvancedColour(colour).outline(),
                g->own ? StringIds::chat_window_me : StringIds::chat_window_partner);
        }

        // The view only repaints what was invalidated. The marker blinks and goes away on its
        // own, so its spot (and where it was last frame, should the view have moved) has to be
        // invalidated each frame while it is up and once more after.
        static void invalidate(const Ui::Window& window)
        {
            if (_lastBounds)
            {
                Gfx::invalidateRegion(_lastBounds->left(), _lastBounds->top(), _lastBounds->right(), _lastBounds->bottom());
                _lastBounds.reset();
            }
            if (const auto g = get(window))
            {
                Gfx::invalidateRegion(g->bounds.left(), g->bounds.top(), g->bounds.right(), g->bounds.bottom());
                _lastBounds = g->bounds;
            }
        }
    }

    // 0x0043B2E4
    static void draw(Ui::Window& window, Gfx::DrawingContext& drawingCtx)
    {
        window.draw(drawingCtx);
        PingMarker::draw(window, drawingCtx);
    }

    static void onUpdate(Ui::Window& window)
    {
        PingMarker::invalidate(window);
    }

    // 0x00468FD3
    void showGridlines()
    {
        auto window = WindowManager::getMainWindow();
        if (window == nullptr || window->viewports[0]->hasFlags(ViewportFlags::gridlines_on_landscape))
        {
            return;
        }

        window->viewports[0]->flags |= ViewportFlags::gridlines_on_landscape;
        window->invalidate();
    }

    // 0x00468FFE
    void hideGridlines()
    {
        if (!Config::get().gridlinesOnLandscape)
        {
            auto window = WindowManager::getMainWindow();
            if (window == nullptr || !window->viewports[0]->hasFlags(ViewportFlags::gridlines_on_landscape))
            {
                return;
            }

            window->viewports[0]->flags &= ~ViewportFlags::gridlines_on_landscape;
            window->invalidate();
        }
    }

    // 0x004793C4
    void showDirectionArrows()
    {
        auto mainWindow = WindowManager::getMainWindow();
        if (mainWindow == nullptr || mainWindow->viewports[0]->hasFlags(ViewportFlags::one_way_direction_arrows))
        {
            return;
        }

        mainWindow->viewports[0]->flags |= ViewportFlags::one_way_direction_arrows;
        mainWindow->invalidate();
    }

    // 0x004793EF
    void hideDirectionArrows()
    {
        auto mainWindow = WindowManager::getMainWindow();
        if (mainWindow == nullptr || !mainWindow->viewports[0]->hasFlags(ViewportFlags::one_way_direction_arrows))
        {
            return;
        }

        mainWindow->viewports[0]->flags &= ~ViewportFlags::one_way_direction_arrows;
        mainWindow->invalidate();
    }

    void viewportFocusOnEntity(Window& main, EntityId targetEntity)
    {
        if (main.viewports[0] == nullptr)
        {
            return;
        }

        main.viewportConfigurations[0].viewportTargetSprite = targetEntity;
    }

    bool viewportIsFocusedOnEntity(const Window& main, EntityId targetEntity)
    {
        if (targetEntity == EntityId::null || main.viewports[0] == nullptr)
        {
            return false;
        }

        return main.viewportConfigurations[0].viewportTargetSprite == targetEntity;
    }

    bool viewportIsFocusedOnAnyEntity(const Window& main)
    {
        if (main.viewports[0] == nullptr)
        {
            return false;
        }

        return main.viewportConfigurations[0].viewportTargetSprite != EntityId::null;
    }

    // Stop following the followed entity, leaving the viewport centred on it.
    void viewportUnfocusFromEntity(Window& main)
    {
        if (main.viewports[0] == nullptr)
        {
            return;
        }

        if (main.viewportConfigurations[0].viewportTargetSprite == EntityId::null)
        {
            return;
        }

        auto entity = EntityManager::get<EntityBase>(main.viewportConfigurations[0].viewportTargetSprite);
        main.viewportConfigurations[0].viewportTargetSprite = EntityId::null;
        main.viewportCentreOnTile(entity->position);
    }

    static constexpr WindowEventList kEvents = {
        .onUpdate = onUpdate,
        .draw = draw,
    };

    static const WindowEventList& getEvents()
    {
        return kEvents;
    }
}
