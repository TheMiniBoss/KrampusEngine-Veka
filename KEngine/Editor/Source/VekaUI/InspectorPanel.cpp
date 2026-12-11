#include "InspectorPanel.h"
#include "EditorContext.h"

#include "Actors/Actor.h"
#include "Components/Component.h"
#include "Managers/LevelManager.h"
#include "Scene/Scene.h"
#include "UI/Widgets/Widget.h"

#include <algorithm>
#include <limits>
#include <utility>

using namespace Krampus;

namespace
{
	template <typename Object>
	std::vector<IGameObject*> ComponentsOf(Object& _owner)
	{
		std::vector<IGameObject*> _components;
		for (const auto& _component : _owner.GetComponents()) _components.push_back(_component.get());
		return _components;
	}

	template <typename Access, typename Value>
	auto TransformAccess(Access Transform::* _member, Value (*_read)(Access),
		void (*_write)(Access&, const Value&))
	{
		return std::pair{
			[_member, _read](IGameObject* _object) -> PropertyValue
			{
				const auto _transform = dynamic_cast<ITransformable&>(*_object).GetLocalTransform();
				return _read(_transform.*_member);
			},
			[_member, _write](IGameObject* _object, const PropertyValue& _value)
			{
				auto& _objectTransform = dynamic_cast<ITransformable&>(*_object);
				auto _transform = _objectTransform.GetLocalTransform();
				_write(_transform.*_member, std::get<Value>(_value));
				_objectTransform.SetLocalTransform(_transform);
			}};
	}
}

PropertyInfo InspectorPanel::Property(std::string _name, PropertyType _type, std::string _help,
	std::function<PropertyValue(IGameObject*)> _read, std::function<void(IGameObject*, const PropertyValue&)> _write)
{
	PropertyInfo _property;
	_property.name = std::move(_name);
	_property.type = _type;
	_property.tooltip = std::move(_help);
	_property.get = std::move(_read);
	_property.set = std::move(_write);
	return _property;
}

void InspectorPanel::Setup(VekaContext* _context)
{
	// Veka allocates these hooks by position. Keep the existing slots in order as larger selections grow the pool.
	for (auto& _slot : slots)
	{
		_slot.boolean = veka_state_new_bool(_context, false);
		_slot.integer = veka_state_new_int(_context, 0);
		_slot.number = veka_state_new_number(_context, 0.);
		_slot.second = veka_state_new_number(_context, 0.);
		_slot.text = veka_state_new_string(_context, "");
		_slot.color = veka_state_new_color(_context, { 0.f, 0.f, 0.f, 1.f });
	}
	if (!model || model->seeded || model->header.empty()) return;
	for (const auto& _field : model->header) WriteState(_field);
	for (const auto& _section : model->sections) SeedSection(_context, _section);
	veka_state_set_int(_context, slots[model->addSlot].integer, 0);
	veka_state_set_bool(_context, slots[model->addSlot].boolean, false);
	model->seeded = true;
}

void InspectorPanel::SeedSection(VekaContext* _context, const Section& _section)
{
	veka_state_set_bool(_context, slots[_section.slot].boolean, true);
	for (const auto& _field : _section.fields)
	{
		if (!_field.choices.empty() && _field.property.type != PropertyType::Enum)
			veka_state_set_bool(_context, slots[_field.slot].boolean, false);
		WriteState(_field);
	}
	for (const auto& _child : _section.sections) SeedSection(_context, _child);
}

InspectorPanel::Field& InspectorPanel::AddField(Model& _model, std::vector<Field>& _fields, IGameObject& _object, PropertyInfo _property,
	std::function<std::vector<Choice>(IGameObject*)> _choices)
{
	const std::size_t _slot = _model.slotCount++;
	if (_property.type == PropertyType::Flags)
		_model.slotCount += std::min<std::size_t>(_property.flagNames.size(), std::numeric_limits<unsigned int>::digits);
	Field& _field = _fields.emplace_back(this, &_object, std::move(_property), _slot);
	_field.choiceSource = std::move(_choices);
	_field.visible = !_field.property.visible || _field.property.visible(&_object);
	_field.value = _field.property.get(&_object);
	SetChoices(_field);
	return _field;
}

void InspectorPanel::AddReflectedFields(Model& _model, Section& _section, IGameObject& _object)
{
	if (const auto* _type = ClassRegistry::Find(ClassNameOf(_object)))
		for (const auto* _property : _type->GetProperties())
		{
			if (!_property->get) continue;
			switch (_property->type)
			{
			case PropertyType::Events:
			case PropertyType::InputBindings:
			case PropertyType::MessageBindings: AddEventProperty(_model, _section, _object, *_property); break;
			case PropertyType::InputContexts: AddInputContexts(_model, _section, _object, *_property); break;
			default: AddField(_model, _section.fields, _object, *_property); break;
			}
		}
	AddMaterial(_model, _section, _object);
}

std::unique_ptr<InspectorPanel::Model> InspectorPanel::MakeModel(int _serial, Actor* _actor, Widget* _widget,
	std::vector<IGameObject*> _components)
{
	auto _model = std::make_unique<Model>();
	_model->viewId = ++nextViewId;
	_model->serial = _serial;
	_model->actor = _actor;
	_model->widget = _widget;
	_model->components = std::move(_components);
	IGameObject* _owner = _widget ? static_cast<IGameObject*>(_widget) : _actor;
	if (!_owner)
		return _model;

	_model->className = ClassNameOf(*_owner);
	AddField(*_model, _model->header, *_owner, Property("Name", PropertyType::String,
		"Name of the selected object. Commit with Enter or by leaving the field.",
		[](IGameObject* _object) { return std::string(_object->GetName()); },
		[](IGameObject* _object, const PropertyValue& _value) { _object->SetName(String(std::get<std::string>(_value))); }));
	const auto _active = [](const char* _help)
	{
		return Property("Active", PropertyType::Bool, _help,
			[](IGameObject* _object) { return _object->IsActive(); },
			[](IGameObject* _object, const PropertyValue& _value) { _object->SetActive(std::get<bool>(_value)); });
	};
	AddField(*_model, _model->header, *_owner, _active("Enable updates and rendering for this object."));

	auto& _transform = _model->sections.emplace_back(this, _widget ? "Transform (HUD)" : "Transform", _model->slotCount++);
	const auto _vector = +[](FVector2 _value) { return _value; };
	const auto _assign = +[](FVector2& _target, const FVector2& _value) { _target = _value; };
	const auto _addTransform = [&](const char* _name, PropertyType _type, const char* _help, auto _access)
	{
		AddField(*_model, _transform.fields, *_owner, Property(_name, _type, _help, _access.first, _access.second));
	};
	_addTransform("Position", PropertyType::Vector2, "Local X and Y coordinates, relative to the parent if present.",
		TransformAccess(&Transform::position, _vector, _assign));
	_addTransform("Rotation", PropertyType::Float, "Local rotation in degrees.",
		TransformAccess(&Transform::rotation, +[](Angle _value) { return _value.ToDegrees(); },
			+[](Angle& _target, const float& _value) { _target = Angle::FromDegrees(_value); }));
	_addTransform("Scale", PropertyType::Vector2, "Local scale along the X and Y axes.",
		TransformAccess(&Transform::scale, _vector, _assign));

	auto& _properties = _model->sections.emplace_back(this, "Properties", _model->slotCount++);
	AddReflectedFields(*_model, _properties, *_owner);
	for (IGameObject* _component : _model->components)
	{
		std::string _title = ClassNameOf(*_component);
		if (_component->GetName() != _title) _title = _component->GetName() + " (" + _title + ")";
		auto& _section = _model->sections.emplace_back(this, std::move(_title), _model->slotCount++, _component);
		AddField(*_model, _section.fields, *_component, _active("Enable this component."));
		AddReflectedFields(*_model, _section, *_component);
	}

	const auto _available = _widget ? ClassRegistry::GetWidgetComponentClasses() : ClassRegistry::GetComponentClasses();
	for (const ClassInfo* _type : _available)
	{
		const bool _present = std::ranges::any_of(_model->components, [&](const IGameObject* _component)
			{ return ClassNameOf(*_component) == _type->name; });
		if (!_present && (_widget ? !!_type->widgetComponentFactory : !!_type->componentFactory))
			_model->addClasses.push_back(_type->name);
	}
	std::ranges::sort(_model->addClasses);
	_model->addSlot = _model->slotCount++;
	return _model;
}

bool InspectorPanel::OwnerAlive(const Model& _model) const
{
	auto* _level = context.GetLevel();
	if (!_level || _model.serial != context.engine->GetLevelManager()->GetLevelSerial()) return false;
	if (_model.widget)
		return std::ranges::any_of(_level->GetHUD().GetWidgets(), [&](const auto& _widget)
			{ return _widget.get() == _model.widget && !_widget->IsPendingDestroy(); });
	if (_model.actor)
		return std::ranges::any_of(_level->GetActorManager().GetActors(), [&](const auto& _actor)
			{ return _actor.get() == _model.actor && !_actor->IsPendingDestroy(); });
	return false;
}

bool InspectorPanel::Update()
{
	const int _serial = context.engine->GetLevelManager()->GetLevelSerial();
	Actor* _actor = context.selectedWidget ? nullptr : context.selected;
	Widget* _widget = context.selectedWidget;
	std::vector<IGameObject*> _components;
	if (_widget) _components = ComponentsOf(*_widget);
	else if (_actor) _components = ComponentsOf(*_actor);
	const bool _sameSelection = model && model->serial == _serial && model->actor == _actor && model->widget == _widget;
	if (!_sameSelection || model->components != _components || model->rebuild
		|| (OwnerAlive(*model) && std::ranges::any_of(model->sections, [this](const Section& _section) { return LayoutChanged(_section); })))
	{
		previous = std::move(model);
		model = MakeModel(_serial, _actor, _widget, std::move(_components));
		if (_sameSelection) model->viewId = previous->viewId;
		if (slots.size() < model->slotCount) slots.resize(model->slotCount);
		return true;
	}
	if (!model->seeded || !OwnerAlive(*model)) return false;
	bool _changed = false;
	for (auto& _field : model->header) _changed |= SyncField(_field);
	for (auto& _section : model->sections) _changed |= SyncSection(_section);
	return _changed;
}

bool InspectorPanel::LayoutChanged(const Section& _section) const
{
	return (_section.layoutChanged && _section.layoutChanged())
		|| std::ranges::any_of(_section.sections, [this](const Section& _child) { return LayoutChanged(_child); });
}

bool InspectorPanel::SyncSection(Section& _section)
{
	bool _changed = false;
	for (auto& _field : _section.fields) _changed |= SyncField(_field);
	for (auto& _child : _section.sections) _changed |= SyncSection(_child);
	for (auto& _action : _section.actions)
		if (_action.available)
		{
			const bool _disabled = !_action.available(_action.object);
			_changed |= std::exchange(_action.disabled, _disabled) != _disabled;
		}
	return _changed;
}

bool InspectorPanel::ApplySection(Section& _section)
{
	bool _changed = false;
	for (auto& _field : _section.fields) _changed |= ApplyField(_field);
	for (auto& _child : _section.sections) _changed |= ApplySection(_child);
	return _changed;
}

bool InspectorPanel::ObjectAlive(IGameObject* _object) const
{
	if (model->actor == _object || model->widget == _object) return true;
	const auto _contains = [&](const auto& _owner)
	{
		return std::ranges::any_of(_owner.GetComponents(), [&](const auto& _component) { return _component.get() == _object; });
	};
	return model->widget ? _contains(*model->widget) : _contains(*model->actor);
}

bool InspectorPanel::Editable(const Field& _field) const
{
	return !context.playing && _field.visible && !_field.property.readOnly && _field.property.set && ObjectAlive(_field.object);
}

bool InspectorPanel::ApplyEdits()
{
	Action* _action = std::exchange(pendingAction, nullptr);
	if (!model || !model->seeded || context.playing || !OwnerAlive(*model)) return false;
	bool _changed = false;
	for (auto& _field : model->header) _changed |= ApplyField(_field);
	for (auto& _section : model->sections) _changed |= ApplySection(_section);
	if (_action && !_action->disabled && ObjectAlive(_action->object)) _changed |= _action->run(_action->object);
	return ApplyComponents() || _changed;
}

void InspectorPanel::QueueAction(VekaContext*, void* _user)
{
	auto* _action = static_cast<Action*>(_user);
	_action->panel->pendingAction = _action;
}

bool InspectorPanel::ApplyComponents()
{
	if (auto* _remove = std::exchange(model->remove, nullptr))
	{
		const auto _contains = [&](const auto& _owner)
		{
			return std::ranges::any_of(_owner.GetComponents(), [&](const auto& _component) { return _component.get() == _remove; });
		};
		if (model->widget ? !_contains(*model->widget) : !_contains(*model->actor)) return false;
		context.history.Record(context, "Remove " + ClassNameOf(*_remove));
		if (model->widget) model->widget->RemoveComponentInstance(static_cast<WidgetComponent*>(_remove));
		else model->actor->RemoveComponentInstance(static_cast<Component*>(_remove));
		return true;
	}
	auto* _slot = slots[model->addSlot].integer;
	const auto _index = veka_state_get_int(nullptr, _slot);
	if (_index <= 0) return false;
	veka_state_set_int(nullptr, _slot, 0);
	veka_state_set_bool(nullptr, slots[model->addSlot].boolean, false);
	if (static_cast<std::size_t>(_index) > model->addClasses.size()) return false;
	const std::string& _name = model->addClasses[_index - 1];
	const auto* _type = ClassRegistry::Find(_name);
	if (!_type) return false;
	const auto _contains = [&](const auto& _owner)
	{
		return std::ranges::any_of(_owner.GetComponents(), [&](const auto& _component) { return ClassNameOf(*_component) == _name; });
	};
	if (model->widget && _type->widgetComponentFactory && !_contains(*model->widget))
	{
		context.history.Record(context, "Add " + _name);
		_type->widgetComponentFactory(model->widget);
		return true;
	}
	if (model->actor && _type->componentFactory && !_contains(*model->actor))
	{
		context.history.Record(context, "Add " + _name);
		_type->componentFactory(model->actor);
		return true;
	}
	return false;
}

void InspectorPanel::RemoveComponent(VekaContext*, void* _user)
{
	auto& _section = *static_cast<Section*>(_user);
	auto& _model = *_section.panel->model;
	if (std::ranges::any_of(_model.sections, [&](const Section& _active) { return &_active == &_section; }))
		_model.remove = _section.component;
}
