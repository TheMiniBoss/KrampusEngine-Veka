#include "InspectorPanel.h"
#include "EditorContext.h"

#include "Actors/Actor.h"
#include "Components/InputComponent.h"
#include "GameplayTags/GameplayTag.h"
#include "Input/InputAssets.h"
#include "Managers/InputManager.h"
#include "Scene/Scene.h"
#include "UI/Widgets/Widget.h"

#include <algorithm>
#include <array>
#include <sstream>

using namespace Krampus;

namespace
{
	using Bindings = std::vector<InputComponent::Binding>;

	constexpr std::array inputTriggers{
		InputTriggerEvent::Started, InputTriggerEvent::Ongoing, InputTriggerEvent::Triggered,
		InputTriggerEvent::Completed, InputTriggerEvent::Canceled,
	};

	std::string Encoded(const PropertyInfo& _property, IGameObject* _object)
	{
		return std::get<std::string>(_property.get(_object));
	}

	bool CanEdit(const PropertyInfo& _property, IGameObject* _object)
	{
		return _property.set && !_property.readOnly && (!_property.visible || _property.visible(_object));
	}

	bool UsesSource(const Bindings& _bindings, const std::string& _name)
	{
		return std::ranges::any_of(_bindings, [&](const InputComponent::Binding& _item) { return _item.source == _name; });
	}

	std::vector<std::string> ContextNames(const std::string& _text)
	{
		std::istringstream _stream(_text);
		std::vector<std::string> _names;
		for (std::string _name; std::getline(_stream, _name, ',');)
		{
			const auto _start = _name.find_first_not_of(" \t");
			if (_start != std::string::npos) _names.push_back(_name.substr(_start, _name.find_last_not_of(" \t") - _start + 1));
		}
		return _names;
	}

	std::string JoinContexts(const std::vector<std::string>& _names)
	{
		std::string _text;
		for (const auto& _name : _names) _text += (_text.empty() ? "" : ", ") + _name;
		return _text;
	}

	struct CallList
	{
		std::shared_ptr<const PropertyInfo> property;
		std::optional<std::size_t> binding;

		EventList Read(IGameObject* _object) const
		{
			const std::string _text = Encoded(*property, _object);
			if (!binding) return EventList::Decode(_text);
			auto _bindings = InputComponent::DecodeBindings(_text);
			return *binding < _bindings.size() ? std::move(_bindings[*binding].calls) : EventList{};
		}

		std::optional<EventCall> CallAt(IGameObject* _object, std::size_t _index) const
		{
			auto _list = Read(_object);
			if (_index >= _list.calls.size()) return std::nullopt;
			return std::move(_list.calls[_index]);
		}

		std::optional<std::string> Change(IGameObject* _object, const std::function<bool(EventList&)>& _edit) const
		{
			if (!CanEdit(*property, _object)) return std::nullopt;
			const auto _text = Encoded(*property, _object);
			if (!binding)
			{
				auto _list = EventList::Decode(_text);
				if (_edit(_list)) return _list.Encode();
			}
			else
			{
				auto _bindings = InputComponent::DecodeBindings(_text);
				if (*binding < _bindings.size() && _edit(_bindings[*binding].calls)) return InputComponent::EncodeBindings(_bindings);
			}
			return std::nullopt;
		}
	};

	std::string TargetLabel(const std::string& _target)
	{
		if (_target.empty()) return "Self";
		if (_target.starts_with("A:")) return "Actor: " + _target.substr(2);
		if (_target.starts_with("W:")) return "Widget: " + _target.substr(2);
		if (_target.starts_with("T:")) return "Tag: " + _target.substr(2);
		return _target;
	}

	const ClassInfo* TargetClass(IGameObject* _owner, const EventCall& _call)
	{
		if (_call.target == "Game") return ClassRegistry::Find("Game");
		if (auto* _target = EventList::Resolve(_owner, _call)) return ClassRegistry::Find(ClassNameOf(*_target));
		if (_call.target.starts_with("T:")) return ClassRegistry::Find(_call.component.empty() ? "Actor" : _call.component);
		return nullptr;
	}

	const FunctionInfo* FindFunction(const ClassInfo* _type, const std::string& _name)
	{
		if (!_type || _name.empty()) return nullptr;
		const FunctionInfo* _selected = nullptr;
		for (const auto* _function : _type->GetFunctions())
			if (_function->name == _name) _selected = _function;
		return _selected;
	}

	PropertyValue DefaultArgument(PropertyType _type)
	{
		switch (_type)
		{
		case PropertyType::Bool: return false;
		case PropertyType::Int: return 0;
		case PropertyType::Float: return 0.f;
		case PropertyType::Vector2: return FVector2{};
		case PropertyType::Color: return Color::White();
		default: return std::string{};
		}
	}

	bool CanPassValue(const FunctionInfo& _function)
	{
		PropertyValue _unused;
		return _function.hasArgument && EventList::ConvertEventValue(0.f, _function.argumentType, _unused);
	}
}

void InspectorPanel::AddCalls(Model& _model, Section& _parent, IGameObject& _object, const PropertyInfo& _property,
	std::optional<std::size_t> _binding, bool _actionValue)
{
	const CallList _source{ std::make_shared<PropertyInfo>(_property), _binding };
	const auto _list = _source.Read(&_object);
	const bool _locked = _property.readOnly || !_property.set;
	for (std::size_t _i = 0; _i < _list.calls.size(); ++_i)
	{
		const EventCall& _call = _list.calls[_i];
		auto& _section = _parent.sections.emplace_back(this, _call.function.empty()
			? "Call " + std::to_string(_i + 1) : _call.function + " · " + TargetLabel(_call.target), _model.slotCount++);
		const auto _add = [&](std::string _label, PropertyType _type, std::string _help, PropertyValue _fallback,
			auto _read, auto _write, bool _rebuild, std::function<std::vector<Choice>(IGameObject*)> _choices = {})
		{
			const std::string _key = std::format("event.{}.{}.{}.{}", _property.name,
				_binding ? std::to_string(*_binding) : "-", _i, _label);
			auto _field = Property(std::move(_label), _type, std::move(_help),
				[_source, _i, _read, _fallback](IGameObject* _owner) -> PropertyValue
				{
					if (auto _current = _source.CallAt(_owner, _i)) return _read(*_current, _fallback);
					return _fallback;
				},
				[this, _source, _i, _write, _rebuild](IGameObject* _owner, const PropertyValue& _value)
				{
					const auto _text = _source.Change(_owner, [&](EventList& _calls)
					{
						if (_i >= _calls.calls.size()) return false;
						_write(_owner, _calls.calls[_i], _value);
						return true;
					});
					if (_text)
					{
						_source.property->set(_owner, *_text);
						model->rebuild |= _rebuild;
					}
				});
			_field.readOnly = _locked;
			_field.visible = _property.visible;
			AddField(_model, _section.fields, _object, std::move(_field), std::move(_choices)).historyKey = _key;
		};
		_add("Target", PropertyType::String, "Object receiving the event, or all actors matching a gameplay tag.", std::string{},
			[](const EventCall& _current, const PropertyValue&) { return _current.target; },
			[](IGameObject*, EventCall& _current, const PropertyValue& _value)
			{
				_current = EventCall{ .target = std::get<std::string>(_value) };
			}, true, [this](IGameObject*)
			{
				std::vector<Choice> _choices{ { "Self", {} }, { "Game", "Game" } };
				const auto _addTarget = [&](const std::string& _key) { _choices.push_back({ TargetLabel(_key), _key }); };
				for (const auto& _tag : GameplayTagsManager::GetAllTags()) _addTarget("T:" + _tag.GetName());
				if (auto* _level = context.GetLevel())
				{
					for (const auto& _actor : _level->GetActorManager().GetActors())
						if (!_actor->IsPendingDestroy()) _addTarget("A:" + _actor->GetName());
					for (const auto& _widget : _level->GetHUD().GetWidgets())
						if (!_widget->IsPendingDestroy()) _addTarget("W:" + _widget->GetName());
				}
				return _choices;
			});
		if (_call.target != "Game")
			_add("Component", PropertyType::String, "Look up the function on the target or on one of its components.", std::string{},
				[](const EventCall& _current, const PropertyValue&) { return _current.component; },
				[](IGameObject*, EventCall& _current, const PropertyValue& _value)
				{
					_current = EventCall{ .target = _current.target, .component = std::get<std::string>(_value) };
				}, true, [_source, _i](IGameObject* _owner)
				{
					std::vector<Choice> _choices{ { "(Target itself)", {} } };
					auto _root = _source.CallAt(_owner, _i);
					if (!_root) return _choices;
					_root->component.clear();
					auto* _target = EventList::Resolve(_owner, *_root);
					const auto _append = [&](const auto& _items)
					{
						for (const auto& _item : _items)
						{
							const auto _name = ClassNameOf(*_item);
							_choices.push_back({ _name, _name });
						}
					};
					if (auto* _actor = dynamic_cast<Actor*>(_target)) _append(_actor->GetComponents());
					else if (auto* _widget = dynamic_cast<Widget*>(_target)) _append(_widget->GetComponents());
					else if (_root->target.starts_with("T:"))
						for (const auto* _type : ClassRegistry::GetComponentClasses()) _choices.push_back({ _type->name, _type->name });
					return _choices;
				});
		const auto* _class = TargetClass(&_object, _call);
		const auto* _function = FindFunction(_class, _call.function);
		_add("Function", PropertyType::String, "Reflected function invoked when the event fires.", std::string{},
			[](const EventCall& _current, const PropertyValue&) { return _current.function; },
			[](IGameObject* _owner, EventCall& _current, const PropertyValue& _value)
			{
				_current.function = std::get<std::string>(_value);
				_current.argument = std::string{};
				_current.useEventValue = false;
				if (const auto* _selected = FindFunction(TargetClass(_owner, _current), _current.function); _selected && _selected->hasArgument)
					_current.argument = DefaultArgument(_selected->argumentType);
			}, true, [_source, _i](IGameObject* _owner)
			{
				std::vector<Choice> _choices{ { "(Choose a function)", {} } };
				if (const auto _current = _source.CallAt(_owner, _i))
					if (const auto* _target = TargetClass(_owner, *_current))
						for (const auto* _fn : _target->GetFunctions())
							if (std::ranges::find(_choices, _fn->name, &Choice::value) == _choices.end())
								_choices.push_back({ _fn->name, _fn->name });
				return _choices;
			});
		if (!_class) _section.status = "Target unavailable";
		else if (!_call.function.empty() && !_function) _section.status = "Function unavailable on this target";
		else if (_class->GetFunctions().empty()) _section.status = "No reflected function on this target";
		if (_function && _function->hasArgument)
		{
			const bool _canPass = _actionValue && CanPassValue(*_function);
			if (_canPass)
				_add("Pass Action Value", PropertyType::Bool, "Convert the input action value to the function argument.", false,
					[](const EventCall& _current, const PropertyValue&) { return _current.useEventValue; },
					[](IGameObject*, EventCall& _current, const PropertyValue& _value) { _current.useEventValue = std::get<bool>(_value); }, true);
			if (!_canPass || !_call.useEventValue)
				_add("Argument", _function->argumentType, "Fixed value passed to the function.", DefaultArgument(_function->argumentType),
					[](const EventCall& _current, const PropertyValue& _expected)
					{
						return _current.argument.index() == _expected.index() ? _current.argument : _expected;
					}, [](IGameObject*, EventCall& _current, const PropertyValue& _value) { _current.argument = _value; }, false);
		}
		_section.actions.push_back({ this, &_object, "Remove Call", "Remove this function call.",
			[this, _source, _i](IGameObject* _owner)
			{
				const auto _text = _source.Change(_owner, [_i](EventList& _calls)
				{
					if (_i >= _calls.calls.size()) return false;
					_calls.calls.erase(_calls.calls.begin() + _i);
					return true;
				});
				if (!_text) return false;
				context.history.Record(context, "Remove event call");
				_source.property->set(_owner, *_text);
				model->rebuild = true;
				return true;
			}, _locked });
	}
	_parent.actions.push_back({ this, &_object, "Add Call", "Add a function call to this event.",
		[this, _source](IGameObject* _owner)
		{
			const auto _text = _source.Change(_owner, [](EventList& _calls)
			{
				_calls.calls.emplace_back();
				return true;
			});
			if (!_text) return false;
			context.history.Record(context, "Add event call");
			_source.property->set(_owner, *_text);
			model->rebuild = true;
			return true;
		}, _locked });
}

void InspectorPanel::AddEventProperty(Model& _model, Section& _parent, IGameObject& _object, const PropertyInfo& _property)
{
	const bool _visible = !_property.visible || _property.visible(&_object);
	auto& _section = _parent.sections.emplace_back(this, _property.name, _model.slotCount++);
	_section.help = _property.tooltip;
	_section.layoutChanged = [ptr = &_object, visible = _visible, predicate = _property.visible]
		{ return predicate && predicate(ptr) != visible; };
	if (!_visible) { _section.hidden = true; return; }
	if (_property.type == PropertyType::Events)
	{
		AddCalls(_model, _section, _object, _property, std::nullopt, false);
		return;
	}
	const bool _messages = _property.type == PropertyType::MessageBindings;
	const bool _locked = _property.readOnly || !_property.set;
	const auto _bindings = InputComponent::DecodeBindings(Encoded(_property, &_object));
	for (std::size_t _i = 0; _i < _bindings.size(); ++_i)
	{
		std::string _action;
		InputTriggerEvent _trigger = InputTriggerEvent::Triggered;
		const bool _isAction = !_messages && InputComponent::ParseActionSource(_bindings[_i].source, _action, _trigger);
		auto& _binding = _section.sections.emplace_back(this, _isAction ? "Action: " + _action : _bindings[_i].source, _model.slotCount++);
		if (_isAction)
		{
			auto _phase = Property("Trigger", PropertyType::Enum, "Input phase that runs the calls.",
				[_property, _i](IGameObject* _target) -> PropertyValue
				{
					const auto _current = InputComponent::DecodeBindings(Encoded(_property, _target));
					InputTriggerEvent _event = InputTriggerEvent::Triggered;
					std::string _name;
					if (_i < _current.size()) InputComponent::ParseActionSource(_current[_i].source, _name, _event);
					return static_cast<int>(std::ranges::find(inputTriggers, _event) - inputTriggers.begin());
				},
				[_property, _i](IGameObject* _target, const PropertyValue& _value)
				{
					auto _current = InputComponent::DecodeBindings(Encoded(_property, _target));
					std::string _name;
					InputTriggerEvent _event = InputTriggerEvent::Triggered;
					if (_i >= _current.size() || !InputComponent::ParseActionSource(_current[_i].source, _name, _event)) return;
					_current[_i].source = InputComponent::ActionSource(_name, inputTriggers[std::get<int>(_value)]);
					_property.set(_target, InputComponent::EncodeBindings(_current));
				});
			for (const auto _event : inputTriggers) _phase.flagNames.emplace_back(ToString(_event));
			_phase.readOnly = _locked;
			_phase.visible = _property.visible;
			AddField(_model, _binding.fields, _object, std::move(_phase)).historyKey = _property.name + ".trigger." + std::to_string(_i);
		}
		AddCalls(_model, _binding, _object, _property, _i, _isAction);
		_binding.actions.push_back({ this, &_object, _messages ? "Remove Message" : "Remove Input",
			"Remove this binding and its calls.", [this, _property, _i](IGameObject* _target)
			{
				auto _current = InputComponent::DecodeBindings(Encoded(_property, _target));
				if (_i >= _current.size() || !CanEdit(_property, _target)) return false;
				context.history.Record(context, "Remove binding");
				_current.erase(_current.begin() + _i);
				_property.set(_target, InputComponent::EncodeBindings(_current));
				model->rebuild = true;
				return true;
			}, _locked });
	}
	auto _add = Property(_messages ? "Add Message" : "Add Input", PropertyType::String,
		_messages ? "Name of the network message. Press Enter to add its binding." : "Choose an input action or a raw input event.",
		[](IGameObject*) -> PropertyValue { return std::string{}; },
		[this, _property](IGameObject* _target, const PropertyValue& _value)
		{
			const auto& _name = std::get<std::string>(_value);
			auto _current = InputComponent::DecodeBindings(Encoded(_property, _target));
			if (_name.empty() || UsesSource(_current, _name)) return;
			_current.push_back({ _name, {} });
			_property.set(_target, InputComponent::EncodeBindings(_current));
			model->rebuild = true;
		});
	_add.readOnly = _locked;
	_add.visible = _property.visible;
	std::function<std::vector<Choice>(IGameObject*)> _choices;
	if (!_messages)
		_choices = [this, _property](IGameObject* _target)
		{
			const auto _current = InputComponent::DecodeBindings(Encoded(_property, _target));
			std::vector<Choice> _options{ { "(Choose input)", {} } };
			for (const auto& _action : InputAssets::ListActions())
			{
				const auto _source = InputComponent::ActionSource(_action, InputTriggerEvent::Triggered);
				if (!UsesSource(_current, _source)) _options.push_back({ "Action: " + _action, _source });
			}
			for (const auto& _event : context.engine->GetInputManager()->GetEventNames())
				if (!UsesSource(_current, _event)) _options.push_back({ _event, _event });
			return _options;
		};
	auto& _field = AddField(_model, _section.fields, _object, std::move(_add), std::move(_choices));
	_field.historyKey = _property.name + ".add";
	_field.acceptValue = [_property](IGameObject* _target, const PropertyValue& _value)
	{
		const auto& _name = std::get<std::string>(_value);
		return !_name.empty() && _name.find_first_of("=\r\n") == std::string::npos
			&& !UsesSource(InputComponent::DecodeBindings(Encoded(_property, _target)), _name);
	};
}

void InspectorPanel::AddInputContexts(Model& _model, Section& _parent, IGameObject& _object, const PropertyInfo& _property)
{
	auto& _section = _parent.sections.emplace_back(this, _property.name, _model.slotCount++);
	_section.help = _property.tooltip;
	const auto _encoded = Encoded(_property, &_object);
	_section.hidden = _property.visible && !_property.visible(&_object);
	_section.layoutChanged = [ptr = &_object, _property, _encoded, hidden = _section.hidden]
	{
		const bool _nowHidden = _property.visible && !_property.visible(ptr);
		return Encoded(_property, ptr) != _encoded || _nowHidden != hidden;
	};
	if (_section.hidden) return;
	const bool _locked = _property.readOnly || !_property.set;
	auto _add = Property("Add Context", PropertyType::Asset, "Select an input context or drop a .kinputcontext from Content.",
		[](IGameObject*) -> PropertyValue { return std::string{}; },
		[this, _property](IGameObject* _target, const PropertyValue& _value)
		{
			auto _names = ContextNames(Encoded(_property, _target));
			_names.push_back(std::get<std::string>(_value));
			_property.set(_target, JoinContexts(_names));
			model->rebuild = true;
		});
	_add.readOnly = _locked;
	_add.visible = _property.visible;
	_add.flagNames = { ".kinputcontext" };
	auto& _field = AddField(_model, _section.fields, _object, std::move(_add), [_property](IGameObject* _target)
	{
		const auto _existing = ContextNames(Encoded(_property, _target));
		std::vector<Choice> _choices{ { "(Choose context)", {} } };
		for (const auto& _name : InputAssets::ListContexts())
			if (std::ranges::find(_existing, _name) == _existing.end()) _choices.push_back({ _name, _name });
		return _choices;
	});
	_field.assetFolder = "Input";
	_field.acceptValue = [_property](IGameObject* _target, const PropertyValue& _value)
	{
		const auto& _name = std::get<std::string>(_value);
		const auto _existing = ContextNames(Encoded(_property, _target));
		return !_name.empty() && _name.find(',') == std::string::npos && std::ranges::find(_existing, _name) == _existing.end();
	};
	for (const auto& _name : ContextNames(_encoded))
	{
		const bool _missing = !InputAssets::GetContext(_name);
		_section.actions.push_back({ this, &_object, "Remove " + _name + (_missing ? " (missing)" : ""),
			"Remove this input context from the component.", [this, _property, _name](IGameObject* _target)
			{
				auto _names = ContextNames(Encoded(_property, _target));
				const auto _found = std::ranges::find(_names, _name);
				if (!CanEdit(_property, _target) || _found == _names.end()) return false;
				_names.erase(_found);
				context.history.Record(context, "Remove input context");
				_property.set(_target, JoinContexts(_names));
				model->rebuild = true;
				return true;
			}, _locked });
	}
}
