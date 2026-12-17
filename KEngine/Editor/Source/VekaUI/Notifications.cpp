#include "Notifications.h"

#include <algorithm>
#include <utility>

using namespace Krampus;

namespace
{
	constexpr std::size_t MaxToasts = 5;
	constexpr float Lifetime = 3.5f;
	constexpr float FadeIn = 0.15f;
	constexpr float FadeOut = 0.5f;
}

void Notifications::Push(std::string _text, bool _error)
{
	if (toasts.size() == MaxToasts) toasts.erase(toasts.begin());
	toasts.push_back({ std::move(_text), Clock::now(), _error });
	veka_shared_changed(model.get());
}

void Notifications::Update()
{
	if (toasts.empty()) return;
	const auto _now = Clock::now();
	const auto _elapsed = [_now](const Toast& _toast)
	{
		return std::chrono::duration<float>(_now - _toast.start).count();
	};
	bool _changed = std::erase_if(toasts, [&](const Toast& _toast) { return _elapsed(_toast) >= Lifetime; }) > 0;
	for (auto& _toast : toasts)
	{
		const float _age = _elapsed(_toast);
		const float _opacity = std::min({ 1.f, _age / FadeIn, (Lifetime - _age) / FadeOut });
		_changed |= _toast.opacity != _opacity;
		_toast.opacity = _opacity;
	}
	if (_changed) veka_shared_changed(model.get());
}

VekaElement* Notifications::Overlay(VekaElement* _body)
{
	return veka_overlay(_body, veka_allows_hit_testing(veka_view(nullptr, Body, this), false), VEKA_ALIGNMENT2D_BOTTOM_TRAILING);
}

VekaElement* Notifications::Body(VekaContext*, void* _user)
{
	const auto& _notifications = *static_cast<const Notifications*>(_user);
	veka_shared_read(_notifications.model.get());
	std::vector<VekaElement*> _items;
	_items.reserve(_notifications.toasts.size());
	for (const auto& _toast : _notifications.toasts)
	{
		auto* _text = veka_text(_toast.text.c_str());
		_text = veka_foreground(_text, _toast.error ? VekaColor{ 1.f, 0.64f, 0.64f, 1.f } : VekaColor{ 0.97f, 0.97f, 0.98f, 1.f });
		_items.push_back(veka_opacity(veka_background(veka_padding(_text, 10.f), { 0.16f, 0.17f, 0.19f, 1.f }), _toast.opacity));
	}
	return veka_padding(veka_vstack_aligned(6.f, VEKA_ALIGNMENT_TRAILING, _items.data(), _items.size()), 12.f);
}
