#include "InspectorPanel.h"
#include "ContentDrag.h"
#include "EditorContext.h"

#include "Actors/Actor.h"
#include "Components/Component.h"
#include "Core/ContentPath.h"
#include "Curves/RichCurve.h"
#include "GameplayTags/GameplayTag.h"
#include "Scene/Scene.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <utility>

using namespace Krampus;

namespace
{
	bool SameNumber(float _left, float _right)
	{
		return _left == _right || (std::isnan(_left) && std::isnan(_right));
	}

	bool SameValue(const PropertyValue& _left, const PropertyValue& _right)
	{
		return std::visit([&](const auto& _value)
		{
			using Value = std::decay_t<decltype(_value)>;
			const auto* _other = std::get_if<Value>(&_right);
			if (!_other) return false;
			if constexpr (std::is_same_v<Value, Color>) return _value.ToInteger() == _other->ToInteger();
			else if constexpr (std::is_same_v<Value, FVector2>) return SameNumber(_value.x, _other->x) && SameNumber(_value.y, _other->y);
			else if constexpr (std::is_same_v<Value, float>) return SameNumber(_value, *_other);
			else return _value == *_other;
		}, _left);
	}

	std::size_t FlagCount(const PropertyInfo& _property)
	{
		return std::min<std::size_t>(_property.flagNames.size(), std::numeric_limits<unsigned int>::digits);
	}

	std::optional<CurveType> CurveKind(PropertyType _type)
	{
		switch (_type)
		{
		case PropertyType::Curve: return CurveType::Float;
		case PropertyType::CurveVector: return CurveType::Vector;
		case PropertyType::CurveColor: return CurveType::LinearColor;
		default: return std::nullopt;
		}
	}

	bool MatchesCurve(PropertyType _type, const std::string& _name)
	{
		const auto _kind = CurveKind(_type);
		return !_kind || (CurveAssets::Exists(_name) && CurveAssets::Get(_name).type == *_kind);
	}

	VekaElement* VStack(const std::vector<VekaElement*>& _items, float _spacing = 6.f)
	{
		return veka_vstack_aligned(_spacing, VEKA_ALIGNMENT_LEADING, _items.data(), _items.size());
	}

	VekaElement* Secondary(const char* _label)
	{
		return veka_foreground(veka_text(_label), { 0.63f, 0.67f, 0.73f, 1.f });
	}

	VekaElement* FillWidth(VekaElement* _content)
	{
		const VekaParam _size[]{
			{ "idealWidth", veka_number(0.0) },
			{ "maxWidth", veka_number(std::numeric_limits<double>::infinity()) },
			{ "alignment", veka_string("leading") },
		};
		return veka_modifier(_content, "frame", _size, std::size(_size));
	}

	std::string Lowercase(std::string _text)
	{
		std::ranges::transform(_text, _text.begin(), [](unsigned char _c) { return static_cast<char>(std::tolower(_c)); });
		return _text;
	}
}

void InspectorPanel::SetChoices(Field& _field)
{
	const auto& _property = _field.property;
	_field.choices.clear();
	const auto _append = [&](const std::string& _name, std::string _label)
	{
		_field.choices.push_back({ std::move(_label), _name });
	};
	if (_property.type == PropertyType::Enum)
	{
		for (const auto& _name : _property.flagNames) _append({}, _name);
		return;
	}
	const auto _appendCurrent = [&]
	{
		const auto& _value = std::get<std::string>(_field.value);
		if (std::ranges::none_of(_field.choices, [&](const Choice& _choice) { return _choice.value == _value; }))
			_append(_value, _value + " (unavailable)");
	};
	if (_field.choiceSource)
	{
		_field.choices = _field.choiceSource(_field.object);
		_appendCurrent();
		return;
	}

	const auto _assets = [&](const char* _folder, std::initializer_list<const char*> _extensions)
	{
		_field.assetFolder = _folder;
		for (const auto& _file : ContentPath::List(_folder, _extensions))
		{
			const auto* _kind = ContentPath::KindOf(_file);
			const std::string _name = _kind && !_kind->keepsExtension
				? std::filesystem::path(_file).replace_extension().generic_string() : _file;
			if (MatchesCurve(_property.type, _name)) _append(_name, _name);
		}
	};
	if (_property.IsReference())
	{
		const auto& _actors = context.GetLevel()->GetActorManager().GetActors();
		std::unordered_map<std::string, std::size_t> _nameCounts;
		for (const auto& _actor : _actors)
			if (!_actor->IsPendingDestroy()) ++_nameCounts[_actor->GetName()];
		for (const auto& _actor : _actors)
		{
			if (_actor->IsPendingDestroy()) continue;
			std::string _label = _actor->GetName();
			if (_nameCounts[_label] > 1) _label += std::format(" (#{:x})", _actor->GetId());
			if (_property.type == PropertyType::ActorRef)
			{
				if (_property.accepts && _property.accepts(_actor.get()))
					_append(Reflection::EncodeReference(_actor.get()), _label);
			}
			else
			{
				for (const auto& _component : _actor->GetComponents())
					if (_property.accepts && _property.accepts(_component.get()))
						_append(Reflection::EncodeReference(_component.get()), _label + " / " + ClassNameOf(*_component));
			}
		}
	}
	else
	{
		switch (_property.type)
		{
		case PropertyType::Texture: _assets("Textures", { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif", ".psd", ".hdr", ".pic", ".pnm" }); break;
		case PropertyType::Font: _assets("Fonts", { ".ttf", ".otf" }); break;
		case PropertyType::Sound: _assets("Audio", { ".wav", ".mp3", ".ogg", ".flac" }); break;
		case PropertyType::Scene: _assets("Scenes", { ".ka7" }); break;
		case PropertyType::Shape: _assets("Shapes", { ".kshape" }); break;
		case PropertyType::Curve:
		case PropertyType::CurveVector:
		case PropertyType::CurveColor: _assets("Curves", { ".kcurve" }); break;
		case PropertyType::Asset:
			if (!_property.flagNames.empty())
				if (const auto* _kind = ContentPath::KindOf("asset" + _property.flagNames[0]))
					_assets(_kind->folder, { _kind->extension });
			break;
		case PropertyType::GameplayTag:
			for (const auto& _tag : GameplayTagsManager::GetAllTags()) _append(_tag.GetName(), _tag.GetName());
			break;
		default: return;
		}
	}

	const char* _empty = _property.type == PropertyType::Asset && _property.flagNames.size() > 1
		? _property.flagNames[1].c_str() : "(None)";
	_field.choices.insert(_field.choices.begin(), { _empty, {} });
	_appendCurrent();
}

void InspectorPanel::WriteState(const Field& _field)
{
	const auto& _slot = slots[_field.slot];
	if (!_field.choices.empty() && _field.property.type != PropertyType::Enum)
	{
		const auto& _value = std::get<std::string>(_field.value);
		const auto _choice = std::ranges::find(_field.choices, _value, &Choice::value);
		veka_state_set_int(nullptr, _slot.integer, _choice == _field.choices.end() ? -1 : _choice - _field.choices.begin());
		return;
	}
	if (_field.floatColorChannels)
	{
		veka_state_set_color(nullptr, _slot.color, ParseShaderColor(std::get<std::string>(_field.value)));
		return;
	}
	switch (_field.property.type)
	{
	case PropertyType::Bool: veka_state_set_bool(nullptr, _slot.boolean, std::get<bool>(_field.value)); break;
	case PropertyType::Int:
	case PropertyType::Enum: veka_state_set_int(nullptr, _slot.integer, std::get<int>(_field.value)); break;
	case PropertyType::Float: veka_state_set_number(nullptr, _slot.number, std::get<float>(_field.value)); break;
	case PropertyType::String: veka_state_set_string(nullptr, _slot.text, std::get<std::string>(_field.value).c_str()); break;
	case PropertyType::Vector2:
	{
		const auto& _vector = std::get<FVector2>(_field.value);
		veka_state_set_number(nullptr, _slot.number, _vector.x);
		veka_state_set_number(nullptr, _slot.second, _vector.y);
		break;
	}
	case PropertyType::Color:
	{
		const auto& _color = std::get<Color>(_field.value);
		veka_state_set_color(nullptr, _slot.color, { _color.r / 255.f, _color.g / 255.f, _color.b / 255.f, _color.a / 255.f });
		break;
	}
	case PropertyType::Flags:
	{
		const unsigned int _bits = std::bit_cast<unsigned int>(std::get<int>(_field.value));
		for (std::size_t _i = 0; _i < FlagCount(_field.property); ++_i)
			veka_state_set_bool(nullptr, slots[_field.slot + 1 + _i].boolean, (_bits & (1u << _i)) != 0);
		break;
	}
	default: break;
	}
}

PropertyValue InspectorPanel::ReadState(const Field& _field) const
{
	const auto& _slot = slots[_field.slot];
	if (!_field.choices.empty() && _field.property.type != PropertyType::Enum)
	{
		const auto _index = veka_state_get_int(nullptr, _slot.integer);
		if (_index >= 0 && static_cast<std::size_t>(_index) < _field.choices.size()) return _field.choices[_index].value;
		return _field.value;
	}
	if (_field.floatColorChannels)
		return ShaderColorText(veka_state_get_color(nullptr, _slot.color), _field.floatColorChannels);
	const auto _float = [](VekaState* _state, float _before)
	{
		const double _value = veka_state_get_number(nullptr, _state);
		return std::abs(_value) <= std::numeric_limits<float>::max() ? static_cast<float>(_value) : _before;
	};
	switch (_field.property.type)
	{
	case PropertyType::Bool: return veka_state_get_bool(nullptr, _slot.boolean);
	case PropertyType::Int:
		return static_cast<int>(std::clamp<std::int64_t>(veka_state_get_int(nullptr, _slot.integer),
			std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
	case PropertyType::Enum:
	{
		const auto _index = veka_state_get_int(nullptr, _slot.integer);
		if (_index >= 0 && static_cast<std::size_t>(_index) < _field.choices.size()) return static_cast<int>(_index);
		return _field.value;
	}
	case PropertyType::Float: return _float(_slot.number, std::get<float>(_field.value));
	case PropertyType::String:
		if (const char* _text = veka_state_get_string(nullptr, _slot.text)) return std::string(_text);
		return _field.value;
	case PropertyType::Vector2:
	{
		const auto& _before = std::get<FVector2>(_field.value);
		return FVector2(_float(_slot.number, _before.x), _float(_slot.second, _before.y));
	}
	case PropertyType::Color:
	{
		const auto _color = veka_state_get_color(nullptr, _slot.color);
		const auto _byte = [](float _value) { return static_cast<std::uint8_t>(std::lround(255.f * std::clamp(_value, 0.f, 1.f))); };
		return Color(_byte(_color.r), _byte(_color.g), _byte(_color.b), _byte(_color.a));
	}
	case PropertyType::Flags:
	{
		auto _bits = std::bit_cast<unsigned int>(std::get<int>(_field.value));
		for (std::size_t _i = 0; _i < FlagCount(_field.property); ++_i)
		{
			const unsigned int _mask = 1u << _i;
			if (veka_state_get_bool(nullptr, slots[_field.slot + 1 + _i].boolean)) _bits |= _mask;
			else _bits &= ~_mask;
		}
		return std::bit_cast<int>(_bits);
	}
	default: return _field.value;
	}
}

bool InspectorPanel::SyncField(Field& _field)
{
	const auto& _property = _field.property;
	const bool _visible = !_property.visible || _property.visible(_field.object);
	const bool _visibilityChanged = std::exchange(_field.visible, _visible) != _visible;
	if (_field.editing) return _visibilityChanged;
	const auto _actual = _property.get(_field.object);
	if (SameValue(_actual, _field.value)) return _visibilityChanged;
	_field.value = _actual;
	if (!_field.choices.empty() && _property.type != PropertyType::Enum
		&& std::ranges::none_of(_field.choices, [&](const Choice& _choice) { return _choice.value == std::get<std::string>(_actual); }))
		SetChoices(_field);
	WriteState(_field);
	return true;
}

bool InspectorPanel::ApplyField(Field& _field)
{
	const bool _submitted = std::exchange(_field.textCommit, false);
	const auto _drop = std::exchange(_field.drop, std::nullopt);
	if (!Editable(_field) || (_field.property.type == PropertyType::String && _field.choices.empty() && !_field.floatColorChannels && !_submitted))
		return false;
	const auto& _property = _field.property;
	if (!_field.choices.empty() && _property.type != PropertyType::Enum)
	{
		const bool _open = veka_state_get_bool(nullptr, slots[_field.slot].boolean);
		if (!std::exchange(_field.choicesOpen, _open) && _open)
		{
			SetChoices(_field);
			WriteState(_field);
		}
	}
	const auto _value = _drop ? PropertyValue(*_drop) : ReadState(_field);
	if (SameValue(_value, _field.value)) return false;
	if (_field.acceptValue && !_field.acceptValue(_field.object, _value))
	{
		WriteState(_field);
		return false;
	}
	if (SameValue(_value, _property.get(_field.object))) return SyncField(_field);
	if (_property.IsReference())
	{
		const auto& _id = std::get<std::string>(_value);
		auto* _target = Reflection::ResolveReference(_field.object, _id);
		auto* _actor = dynamic_cast<Actor*>(_target);
		if (auto* _component = dynamic_cast<Component*>(_target)) _actor = _component->GetOwner();
		if (!_id.empty() && (!_actor || _actor->IsPendingDestroy() || !_property.accepts || !_property.accepts(_target)))
		{
			WriteState(_field);
			return false;
		}
	}
	const std::string& _key = _field.historyKey.empty() ? _property.name : _field.historyKey;
	context.history.Record(context, "Edit " + _property.name,
		std::format("inspector:{}:{}:{}", model->serial, static_cast<const void*>(_field.object), _key));
	_property.set(_field.object, _value);
	_field.value = _property.get(_field.object);
	if (!_field.choices.empty() && _property.type != PropertyType::Enum)
		veka_state_set_bool(nullptr, slots[_field.slot].boolean, false);
	if (!_field.choices.empty() && _property.type != PropertyType::Enum
		&& std::ranges::none_of(_field.choices, [&](const Choice& _choice) { return _choice.value == std::get<std::string>(_field.value); }))
		SetChoices(_field);
	WriteState(_field);
	return true;
}

void InspectorPanel::EditingChanged(VekaContext*, bool _editing, void* _user)
{
	auto& _field = *static_cast<Field*>(_user);
	if (_field.editing && !_editing) _field.textCommit = true;
	_field.editing = _editing;
}

void InspectorPanel::SubmitText(VekaContext*, void* _user)
{
	static_cast<Field*>(_user)->textCommit = true;
}

bool InspectorPanel::AcceptDrop(const VekaDragItem* _items, std::size_t _count, float, float, void* _user)
{
	const auto& _field = *static_cast<Field*>(_user);
	const auto _file = VekaUI::DroppedContentPath(_items, _count);
	if (_file.empty() || !_field.assetFolder) return false;
	const auto* _kind = ContentPath::KindOf(_file);
	if (std::string_view(_kind->folder) != _field.assetFolder) return false;
	if (_field.property.type == PropertyType::Asset && _field.property.flagNames.front() != _kind->extension) return false;
	std::error_code _error;
	return std::filesystem::is_regular_file(_file, _error) && MatchesCurve(_field.property.type, ContentPath::AssetNameOf(_file));
}

void InspectorPanel::DropAsset(VekaContext*, const VekaDragItem* _items, std::size_t _count, float _x, float _y, void* _user)
{
	if (AcceptDrop(_items, _count, _x, _y, _user))
		static_cast<Field*>(_user)->drop = ContentPath::AssetNameOf(VekaUI::DroppedContentPath(_items, _count));
}

VekaElement* InspectorPanel::BuildChoices(Slot& _slot, const char* _title, const char* _search,
	const std::vector<const char*>& _labels, std::int64_t _first, bool _disabled)
{
	const auto _toggle = [](VekaContext* _cx, void* _user)
	{
		auto& _choice = *static_cast<Slot*>(_user);
		const bool _open = !veka_state_get_bool(_cx, _choice.boolean);
		if (_open) veka_state_set_string(_cx, _choice.text, "");
		veka_state_set_bool(_cx, _choice.boolean, _open);
	};
	auto* _button = veka_help(veka_disabled(veka_button(_title, _toggle, &_slot), _disabled), _search);
	if (_disabled || !veka_state_get_bool(nullptr, _slot.boolean))
		return veka_popover(_button, _slot.boolean, veka_spacer());

	const char* _query = veka_state_get_string(nullptr, _slot.text);
	const std::string _filter = _query ? Lowercase(_query) : std::string{};
	std::vector<VekaElement*> _rows;
	for (std::size_t _i = 0; _i < _labels.size(); ++_i)
	{
		const char* _label = _labels[_i];
		if (!_filter.empty() && Lowercase(_label).find(_filter) == std::string::npos) continue;
		_rows.push_back(veka_id(veka_help(veka_text(_label), _label), _first + static_cast<std::int64_t>(_i)));
	}
	auto* _list = _rows.empty() ? Secondary("No matches.") : veka_list(_slot.integer, _rows.data(), _rows.size());
	std::vector<VekaElement*> _parts{
		veka_help(veka_text_field(_search, _slot.text), _search),
		veka_frame(_list, -1.f, 230.f),
	};
	return veka_popover(_button, _slot.boolean, veka_frame(veka_padding(VStack(_parts), 8.f), 280.f, -1.f));
}

VekaElement* InspectorPanel::BuildField(Field& _field)
{
	const auto& _property = _field.property;
	auto& _slot = slots[_field.slot];
	const bool _readOnly = context.playing || _property.readOnly || !_property.set;
	const char* _name = _property.name.c_str();
	const bool _limited = std::isfinite(_property.min) && std::isfinite(_property.max) && _property.min < _property.max;
	const VekaNumberFormat _number{ VEKA_NUMBER_STYLE_NUMBER, -1, _limited, _property.min, _property.max, 0.1 };
	VekaElement* _control = nullptr;
	if (!_field.choices.empty())
	{
		std::vector<const char*> _choices;
		for (const auto& _choice : _field.choices) _choices.push_back(_choice.title.c_str());
		if (_property.type == PropertyType::Enum)
			_control = veka_picker("", _slot.integer, _choices.data(), _choices.size(), VEKA_PICKER_STYLE_MENU);
		else
		{
			const auto _index = veka_state_get_int(nullptr, _slot.integer);
			const auto* _label = _index >= 0 && static_cast<std::size_t>(_index) < _choices.size() ? _choices[_index] : "Choose";
			_control = BuildChoices(_slot, _label, "Search values", _choices, 0, _readOnly);
		}
	}
	else if (_field.floatColorChannels || _property.type == PropertyType::Color)
	{
		const auto _range = _field.floatColorChannels ? VEKA_CHANNEL_RANGE_UNIT : VEKA_CHANNEL_RANGE_BYTE;
		const bool _opacity = _field.floatColorChannels != 3;
		VekaElement* _variants[]{
			veka_frame(veka_color_picker_inline("", _slot.color, _opacity, _range), 306.f, -1.f),
			veka_color_picker_range("", _slot.color, _opacity, _range),
		};
		_control = veka_view_that_fits(VEKA_SCROLL_HORIZONTAL, _variants, std::size(_variants));
	}
	else switch (_property.type)
	{
	case PropertyType::Bool:
		_control = veka_toggle(_name, _slot.boolean);
		break;
	case PropertyType::Int:
	{
		const VekaNumberFormat _integer{ VEKA_NUMBER_STYLE_NUMBER, 0, _limited, _property.min, _property.max, 1. };
		_control = veka_int_field(_name, _slot.integer, &_integer);
		break;
	}
	case PropertyType::Float:
		_control = _limited ? veka_slider_exact_entry(veka_slider(_slot.number, _property.min, _property.max, 0.), true)
			: veka_number_field(_name, _slot.number, &_number);
		break;
	case PropertyType::String:
		_control = veka_text_field(_name, _slot.text);
		_control = veka_on_submit(veka_on_editing_changed(_control, EditingChanged, &_field), SubmitText, &_field);
		break;
	case PropertyType::Vector2:
	{
		VekaElement* _axes[]{
			Secondary("X"), veka_number_field("X", _slot.number, &_number),
			Secondary("Y"), veka_number_field("Y", _slot.second, &_number),
		};
		_control = veka_hstack(5.f, _axes, std::size(_axes));
		break;
	}
	case PropertyType::Flags:
	{
		std::vector<VekaElement*> _flags;
		for (std::size_t _i = 0; _i < FlagCount(_property); ++_i)
			_flags.push_back(veka_toggle(_property.flagNames[_i].c_str(), slots[_field.slot + 1 + _i].boolean));
		_control = VStack(_flags, 4.f);
		break;
	}
	default: _control = Secondary("Editor pending"); break;
	}
	_control = veka_disabled(_control, _readOnly);
	if (_property.type != PropertyType::Bool) _control = VStack({ veka_text(_name), _control }, 3.f);
	_control = FillWidth(_control);
	if (!_readOnly && _field.assetFolder)
	{
		const char* _kinds[]{ VekaUI::ContentDragKind };
		_control = veka_drop_destination(_control, _kinds, std::size(_kinds), DropAsset, nullptr, &_field);
		_control = veka_drop_accepts(_control, AcceptDrop, &_field);
	}
	std::string _help = _property.tooltip.empty() ? _property.name : _property.tooltip;
	if (_field.assetFolder && !_readOnly) _help += "\nChoose an asset or drop one from Content.";
	return veka_id(veka_help(_control, _help.c_str()), static_cast<std::int64_t>(_field.slot));
}

VekaElement* InspectorPanel::BuildSection(Section& _section)
{
	std::vector<VekaElement*> _fields;
	for (auto& _field : _section.fields)
		if (_field.visible) _fields.push_back(BuildField(_field));
	if (!_section.status.empty())
	{
		auto* _status = Secondary(_section.status.c_str());
		if (!_section.statusHelp.empty()) _status = veka_help(_status, _section.statusHelp.c_str());
		_fields.push_back(_status);
	}
	for (auto& _child : _section.sections)
		if (!_child.hidden) _fields.push_back(BuildSection(_child));
	for (auto& _action : _section.actions)
		_fields.push_back(veka_help(veka_disabled(veka_button(_action.label.c_str(), QueueAction, &_action),
			_action.disabled || context.playing), _action.help.c_str()));
	if (_fields.empty()) _fields.push_back(Secondary("No properties to show."));
	if (_section.component)
	{
		auto* _remove = veka_disabled(veka_button("Remove Component", RemoveComponent, &_section), context.playing);
		_fields.push_back(veka_help(_remove, "Remove this component from the selected object."));
	}
	auto* _group = veka_disclosure_group(_section.name.c_str(), slots[_section.slot].boolean, VStack(_fields));
	if (!_section.help.empty()) _group = veka_help(_group, _section.help.c_str());
	return veka_id(_group, static_cast<std::int64_t>(_section.slot));
}

VekaElement* InspectorPanel::Build()
{
	if (!model || model->header.empty()) return veka_padding(Secondary("Select an actor or a HUD widget."), 10.f);
	if (!model->seeded) return veka_spacer();
	const std::string _className = (model->widget ? "HUD widget  /  " : "Actor  /  ") + model->className;
	std::vector<VekaElement*> _view{ Secondary(_className.c_str()) };
	for (auto& _field : model->header) _view.push_back(BuildField(_field));
	for (auto& _section : model->sections)
	{
		_view.push_back(veka_divider());
		_view.push_back(BuildSection(_section));
	}
	if (!model->addClasses.empty())
	{
		std::vector<const char*> _classes;
		for (const auto& _name : model->addClasses) _classes.push_back(_name.c_str());
		auto* _picker = BuildChoices(slots[model->addSlot], "Add Component", "Search component classes", _classes, 1, context.playing);
		_view.push_back(veka_divider());
		_view.push_back(veka_help(veka_disabled(_picker, context.playing), "Add a component class to the selected object."));
	}
	auto* _scroll = veka_scroll_view(VEKA_SCROLL_VERTICAL, veka_padding(FillWidth(VStack(_view, 9.f)), 10.f));
	return veka_id(FillWidth(_scroll), model->viewId);
}
