#include "EditorLayer.h"

#include "Actors/Actor.h"
#include "Components/BillboardComponent.h"
#include "Managers/LevelManager.h"
#include "Managers/TextureManager.h"

using namespace Krampus;

sf::FloatRect EditorLayer::BillboardBounds(Actor& _actor) const
{
	const auto* _billboard = _actor.GetComponent<BillboardComponent>();
	if (!_billboard || !_billboard->IsActive()) return {};
	const float _size = std::clamp(_billboard->size, 8.f, 256.f) * editorSettings.uiScale;
	const sf::Vector2f _extent{ _size, _size };
	return { ViewportScreenPoint(_actor.GetPosition()) - _extent * 0.5f, _extent };
}

void EditorLayer::UpdateBillboardTextures()
{
	Level* _level = context.GetLevel();
	if (context.playing || !editorSettings.showBillboards || !_level) return;
	for (const auto& _actor : _level->GetActorManager().GetActors())
	{
		if (!_actor->IsActive() || _actor->IsHiddenInEditor() || _actor->IsPendingDestroy()) continue;
		const auto* _billboard = _actor->GetComponent<BillboardComponent>();
		if (!_billboard || !_billboard->IsActive() || _billboard->texture.empty()) continue;
		auto [_entry, _inserted] = billboardTextures.try_emplace(_billboard->texture);
		if (!_inserted) continue;
		// Import outside Veka's canvas callback, and keep the SFML resource alive until Veka releases it.
		BillboardTexture& _texture = _entry->second;
		_texture.source = M_TEXTURE.GetSharedTexture(String(_billboard->texture));
		if (!_texture.source) continue;
		const sf::Vector2u _size = _texture.source->getSize();
		const VekaTextureFormat _format = _texture.source->isSrgb() ? VEKA_TEXTURE_FORMAT_RGBA8_UNORM_SRGB : VEKA_TEXTURE_FORMAT_RGBA8_UNORM;
		_texture.image = veka_texture_from_native(host, _texture.source->getNativeHandle(), _size.x, _size.y, _format);
		viewportChanged = true;
	}
}

void EditorLayer::DrawBillboards(VekaCanvasCtx* _canvas) const
{
	Level* _level = context.GetLevel();
	if (!editorSettings.showBillboards || !_level || pictureBounds.size.x < 1.f || pictureBounds.size.y < 1.f) return;
	static constexpr const char* glyphs[]{ "\xE2\x97\x8F", "\xE2\x97\x89", "\xE2\x99\xAA", "\xE2\x98\x80",
		"\xE2\x98\x84", "\xE2\x9A\x91", "\xE2\x9A\x99", "\xE2\x98\x85" };
	const sf::FloatRect _picture{ {}, pictureBounds.size };
	using Path = std::unique_ptr<VekaPath, decltype(&veka_path_free)>;
	for (const auto& _actor : _level->GetActorManager().GetActors())
	{
		if (!_actor->IsActive() || _actor->IsHiddenInEditor() || _actor->IsPendingDestroy()) continue;
		const auto* _billboard = _actor->GetComponent<BillboardComponent>();
		if (!_billboard || !_billboard->IsActive()) continue;
		const sf::FloatRect _bounds = BillboardBounds(*_actor);
		if (!_picture.findIntersection(_bounds)) continue;
		const bool _selected = context.IsSelected(_actor.get());
		const bool _hovered = viewportPointer && _bounds.contains(*viewportPointer);
		const Color& _tint = _billboard->tint;
		const VekaColor _ink{ _tint.r / 255.f, _tint.g / 255.f, _tint.b / 255.f, _tint.a / 255.f };
		const VekaColor _selection{ 0.30f, 0.55f, 0.96f, 1.f };
		const auto _texture = billboardTextures.find(_billboard->texture);
		if (_texture != billboardTextures.end() && _texture->second.image)
		{
			veka_canvas_texture_tinted(_canvas, _texture->second.image, _bounds.position.x, _bounds.position.y,
				_bounds.size.x, _bounds.size.y, 0.f, 0.f, 1.f, 1.f, VEKA_FILTER_AUTO, _ink);
			if (_selected || _hovered)
			{
				const Path _ring(veka_path_rounded_rect(_bounds.position.x, _bounds.position.y, _bounds.size.x, _bounds.size.y, 4.f), veka_path_free);
				const VekaStrokeStyle _style = veka_stroke_style(_selected ? 2.f : 1.f);
				veka_canvas_stroke(_canvas, _ring.get(), _selected ? _selection : VekaColor{ 1.f, 1.f, 1.f, 0.55f }, &_style);
			}
			continue;
		}
		const sf::Vector2f _center = _bounds.getCenter();
		const float _half = _bounds.size.x * 0.5f;
		const Path _circle(veka_path_circle(_center.x, _center.y, _half - 1.f), veka_path_free);
		veka_canvas_fill(_canvas, _circle.get(), { 0.07f, 0.075f, 0.09f, _hovered ? 0.90f : 0.75f }, VEKA_FILL_RULE_NON_ZERO);
		const VekaStrokeStyle _style = veka_stroke_style(_selected ? 2.5f : 1.5f);
		veka_canvas_stroke(_canvas, _circle.get(), _selected ? _selection : _ink, &_style);
		const char* _mark = glyphs[std::clamp(_billboard->icon, 0, 7)];
		const float _fontSize = _half * 1.15f;
		float _width = 0.f, _height = 0.f;
		veka_canvas_measure_text(_canvas, _mark, &_width, &_height);
		if (_height <= 0.f) continue;
		const float _scale = _fontSize / _height;
		veka_canvas_begin_layer(_canvas, 1.f);
		veka_canvas_translate(_canvas, _center.x - _width * _scale * 0.5f, _center.y - _height * _scale * 0.5f);
		veka_canvas_scale(_canvas, _scale, _scale);
		veka_canvas_text_styled(_canvas, _mark, 0.f, 0.f, 0.f, _ink);
		veka_canvas_end_layer(_canvas);
	}
}
