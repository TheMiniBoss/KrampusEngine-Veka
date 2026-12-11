#include "EditorLayer.h"

#include "GameFramework/Level.h"
#include "UI/Widgets/Widget.h"
#include "Utilities/System/Drawable.h"

using namespace Krampus;

void EditorLayer::ToggleHudEditing(VekaContext*, void* _user)
{
	auto& _editor = *static_cast<EditorLayer*>(_user);
	if (_editor.context.playing || !_editor.context.GetLevel() || _editor.gizmoDrag || _editor.primaryGesture || _editor.panButton) return;
	if (_editor.hudEditing)
	{
		_editor.CloseHudEditing();
		return;
	}
	_editor.CloseMeasureTool();
	_editor.context.Select(nullptr);
	_editor.contextActor.reset();
	_editor.hudEditing = true;
	_editor.viewportChanged = true;
}

void EditorLayer::CloseHudEditing()
{
	if (!hudEditing) return;
	hudEditing = false;
	context.selectedWidget = nullptr;
	viewportChanged = true;
}

Widget* EditorLayer::SelectedHudWidget() const
{
	Level* _level = context.GetLevel();
	if (!_level || !context.selectedWidget) return nullptr;
	for (const auto& _widget : _level->GetHUD().GetWidgets())
		if (_widget.get() == context.selectedWidget && _widget->IsActive() && !_widget->IsPendingDestroy()) return _widget.get();
	return nullptr;
}

sf::FloatRect EditorLayer::HudViewport() const
{
	Level* _level = context.GetLevel();
	const auto _windowSize = sf::Vector2f(window.getSize());
	if (!_level || _windowSize.x < 1.f || _windowSize.y < 1.f) return {};
	const auto _viewport = window.getViewport(_level->GetHUD().GetView());
	const auto _scale = pictureBounds.size.componentWiseDiv(_windowSize);
	return { sf::Vector2f(_viewport.position).componentWiseMul(_scale), sf::Vector2f(_viewport.size).componentWiseMul(_scale) };
}

FVector2 EditorLayer::HudWorldPoint(sf::Vector2f _pointer) const
{
	const auto _view = context.GetLevel()->GetHUD().GetView();
	const auto _area = HudViewport();
	const auto _relative = (_pointer - _area.position).componentWiseDiv(_area.size);
	return FVector2(_view.getInverseTransform().transformPoint({ 2.f * _relative.x - 1.f, 1.f - 2.f * _relative.y }));
}

sf::Vector2f EditorLayer::HudScreenPoint(FVector2 _point) const
{
	const auto _view = context.GetLevel()->GetHUD().GetView();
	const auto _area = HudViewport();
	const auto _clip = _view.getTransform().transformPoint(_point);
	return _area.position + sf::Vector2f{ (_clip.x + 1.f) * 0.5f, (1.f - _clip.y) * 0.5f }.componentWiseMul(_area.size);
}

Widget* EditorLayer::HudWidgetAt(sf::Vector2f _pointer) const
{
	Level* _level = context.GetLevel();
	if (!_level || !HudViewport().contains(_pointer)) return nullptr;
	const sf::Vector2f _point = HudWorldPoint(_pointer);
	const auto& _widgets = _level->GetHUD().GetWidgets();
	Widget* _picked = nullptr;
	int _front = -1;
	for (auto _it = _widgets.rbegin(); _it != _widgets.rend(); ++_it)
	{
		Widget& _widget = **_it;
		if (!_widget.IsActive() || _widget.IsPendingDestroy()) continue;
		if (const auto _clip = _widget.GetClip(); _clip && !static_cast<sf::FloatRect>(*_clip).contains(_point)) continue;
		const auto _bounds = static_cast<sf::FloatRect>(_widget.GetBounds());
		const bool _hasArea = _bounds.size.x > 0.f && _bounds.size.y > 0.f;
		const bool _hit = _hasArea ? _bounds.contains(_point) : (HudScreenPoint(_widget.GetPosition()) - _pointer).lengthSquared() <= 81.f;
		if (!_hit) continue;
		int _order = 0;
		if (const auto* _draw = dynamic_cast<const IDrawable*>(&_widget)) _order = _draw->GetZOrder();
		for (const auto& _component : _widget.GetComponents())
			if (const auto* _draw = dynamic_cast<const IDrawable*>(_component.get()); _draw && _component->IsActive())
				_order = std::max(_order, static_cast<int>(_draw->GetZOrder()));
		if (_order <= _front) continue;
		_front = _order;
		_picked = &_widget;
	}
	return _picked;
}

void EditorLayer::DrawHudSelection(VekaCanvasCtx* _canvas) const
{
	const Widget* _widget = SelectedHudWidget();
	if (!_widget || !viewportSettings.showSelectionOutline) return;
	const auto _area = HudViewport();
	if (_area.size.x < 1.f || _area.size.y < 1.f) return;
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;
	sf::FloatRect _bounds = static_cast<sf::FloatRect>(_widget->GetBounds());
	if (const auto _clip = _widget->GetClip())
	{
		const auto _visible = _bounds.findIntersection(static_cast<sf::FloatRect>(*_clip));
		if (!_visible) return;
		_bounds = *_visible;
	}
	Path _path(nullptr, veka_path_free);
	if (_bounds.size.x > 0.f && _bounds.size.y > 0.f)
	{
		const auto _min = _bounds.position, _max = _min + _bounds.size;
		const auto _first = HudScreenPoint(_min);
		_path.reset(veka_path_new());
		veka_path_move_to(_path.get(), _first.x, _first.y);
		for (const auto _corner : { sf::Vector2f{ _max.x, _min.y }, _max, sf::Vector2f{ _min.x, _max.y } })
		{
			const auto _point = HudScreenPoint(_corner);
			veka_path_line_to(_path.get(), _point.x, _point.y);
		}
		veka_path_close(_path.get());
	}
	else
	{
		const auto _pivot = HudScreenPoint(_widget->GetPosition());
		_path.reset(veka_path_rect(_pivot.x - 6.f, _pivot.y - 6.f, 12.f, 12.f));
	}
	const VekaStrokeStyle _style = veka_stroke_style(2.f);
	veka_canvas_stroke(_canvas, _path.get(), { 0.26f, 0.8f, 0.95f, 1.f }, &_style);
}

VekaElement* EditorLayer::BuildHudEditingBar()
{
	const Widget* _widget = SelectedHudWidget();
	const std::string _caption = _widget ? std::string("HUD  ") + _widget->GetName() : "Click a widget to edit its HUD transform.";
	VekaElement* _items[]{ veka_spacer(), veka_text(_caption.c_str()),
		veka_help(veka_button("Exit HUD Editing", ToggleHudEditing, this), "Return to picking actors in the scene. Escape also exits HUD editing."),
		veka_spacer() };
	return veka_background_paint(veka_padding(veka_hstack(8.f, _items, std::size(_items)), 4.f), veka_token("WindowBackground", VEKA_HIERARCHY_PRIMARY));
}
