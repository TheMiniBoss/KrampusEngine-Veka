#include "InspectorPanel.h"
#include "EditorContext.h"
#include "Graphics/Shaders/ShaderMaterial.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <sstream>

using namespace Krampus;

namespace
{
	ShaderMaterial& MaterialOf(IGameObject* _object)
	{
		return dynamic_cast<IShaded&>(*_object).material;
	}

	std::vector<float> Numbers(std::string _text)
	{
		std::ranges::replace(_text, ',', ' ');
		std::istringstream _stream(_text);
		_stream.imbue(std::locale::classic());
		std::vector<float> _values;
		for (float _value; _stream >> _value;) _values.push_back(_value);
		return _values;
	}

	float At(const std::vector<float>& _values, std::size_t _index, float _fallback)
	{
		return _index < _values.size() && std::isfinite(_values[_index]) ? _values[_index] : _fallback;
	}
}

VekaColor InspectorPanel::ParseShaderColor(const std::string& _value)
{
	const auto _numbers = Numbers(_value);
	return { At(_numbers, 0, 1.f), At(_numbers, 1, 1.f), At(_numbers, 2, 1.f), At(_numbers, 3, 1.f) };
}

std::string InspectorPanel::ShaderColorText(VekaColor _color, int _channels)
{
	return _channels == 3 ? std::format("{}, {}, {}", _color.r, _color.g, _color.b)
		: std::format("{}, {}, {}, {}", _color.r, _color.g, _color.b, _color.a);
}

void InspectorPanel::AddMaterial(Model& _model, Section& _parent, IGameObject& _object)
{
	auto* _shaded = dynamic_cast<IShaded*>(&_object);
	if (!_shaded) return;
	Section& _section = _parent.sections.emplace_back(this, "Material", _model.slotCount++);
	_section.help = "Choose a shader and its local uniform values.";
	const auto& _material = _shaded->material;
	const auto* _shader = _material.shader.empty() ? nullptr : ShaderLibrary::Get(_material.shader);
	_section.layoutChanged = [ptr = &_object, name = _material.shader, file = _material.file, version = _shader ? _shader->version : -1]
	{
		const auto& _current = MaterialOf(ptr);
		if (_current.shader != name || _current.file != file) return true;
		if (name.empty()) return false;
		const auto* _asset = ShaderLibrary::Get(name);
		return (_asset ? _asset->version : -1) != version;
	};
	if (!_material.file.empty())
	{
		_section.status = "Material asset: " + _material.file;
		_section.statusHelp = "The assigned asset supplies the shader and uniforms used for drawing. The controls below edit the local material.";
	}

	AddField(_model, _section.fields, _object, Property("Shader", PropertyType::String,
		"Shader that renders this component. Its declared uniforms appear below.",
		[](IGameObject* _target) { return MaterialOf(_target).shader; },
		[this](IGameObject* _target, const PropertyValue& _value)
		{
			MaterialOf(_target).shader = std::get<std::string>(_value);
			model->rebuild = true;
		}), [](IGameObject*)
		{
			std::vector<Choice> _choices{ { "(No shader)", {} } };
			for (auto& _name : ShaderLibrary::List()) _choices.push_back({ _name, _name });
			return _choices;
		}).historyKey = "material.shader";

	if (!_shader && !_material.shader.empty())
	{
		_section.status = "Shader file missing";
		_section.statusHelp = ShaderLibrary::FragmentPath(_material.shader).generic_string();
	}
	else if (_shader && !_shader->IsReady())
	{
		_section.status = "Shader compilation failed";
		_section.statusHelp = _shader->error;
	}

	if (_shader)
		for (const ShaderParam& _param : _shader->params)
		{
			using Type = ShaderParam::Type;
			PropertyType _type = PropertyType::String;
			int _channels = 0;
			switch (_param.type)
			{
			case Type::Float: _type = PropertyType::Float; break;
			case Type::Int: _type = PropertyType::Int; break;
			case Type::Bool: _type = PropertyType::Bool; break;
			case Type::Vector2: _type = PropertyType::Vector2; break;
			case Type::Color3: _channels = 3; break;
			case Type::Color4: _channels = 4; break;
			case Type::Texture: _type = PropertyType::Texture; break;
			}
			auto _property = Property(_param.name, _type, _param.help.empty() ? "Shader uniform " + _param.name : _param.help,
				[_param, _channels](IGameObject* _target) -> PropertyValue
				{
					const std::string _value = MaterialOf(_target).ValueOf(_param);
					if (_param.type == Type::Bool) return _value == "true" || _value == "1";
					if (_param.type == Type::Texture) return _value;
					if (_channels) return ShaderColorText(ParseShaderColor(_value), _channels);
					const auto _values = Numbers(_value);
					const float _first = At(_values, 0, 0.f);
					if (_param.type == Type::Vector2) return FVector2(_first, At(_values, 1, 0.f));
					if (_param.type == Type::Int) return static_cast<int>(std::clamp<double>(_first,
						std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
					return _first;
				},
				[_name = _param.name](IGameObject* _target, const PropertyValue& _value)
				{
					MaterialOf(_target).SetParam(_name, std::visit([](const auto& _v) -> std::string
					{
						using Value = std::decay_t<decltype(_v)>;
						if constexpr (std::is_same_v<Value, FVector2>) return std::format("{}, {}", _v.x, _v.y);
						else if constexpr (std::is_same_v<Value, Color>) return {};
						else return std::format("{}", _v);
					}, _value));
				});
			_property.min = _param.min;
			_property.max = _param.max;
			auto& _field = AddField(_model, _section.fields, _object, std::move(_property));
			_field.floatColorChannels = _channels;
			_field.historyKey = "material.uniform." + _param.name;
		}

	_section.actions.push_back({ this, &_object, "Reset Uniforms", "Restore all uniform defaults defined in the shader.",
		[this](IGameObject* _target)
		{
			auto& _values = MaterialOf(_target).values;
			if (_values.empty()) return false;
			context.history.Record(context, "Reset material");
			_values.clear();
			return true;
		}, _material.values.empty(), [](IGameObject* _target) { return !MaterialOf(_target).values.empty(); } });
}
