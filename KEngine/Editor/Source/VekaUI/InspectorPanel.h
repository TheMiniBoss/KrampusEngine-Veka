#pragma once

#include "Reflection/Reflection.h"
#include <veka.h>

#include <deque>
#include <memory>
#include <optional>
#include <vector>

namespace Krampus
{
	class Actor;
	class Widget;
	struct EditorContext;

	class InspectorPanel
	{
	public:
		explicit InspectorPanel(EditorContext& _context) : context(_context) {}
		void Setup(VekaContext* _context);
		bool Update();
		bool ApplyEdits();
		VekaElement* Build();

	private:
		struct Slot
		{
			VekaState* boolean = nullptr;
			VekaState* integer = nullptr;
			VekaState* number = nullptr;
			VekaState* second = nullptr;
			VekaState* text = nullptr;
			VekaState* color = nullptr;
		};

		struct Choice
		{
			std::string title;
			std::string value;
		};

		struct Field
		{
			InspectorPanel* panel;
			IGameObject* object;
			PropertyInfo property;
			std::size_t slot;
			PropertyValue value;
			std::vector<Choice> choices;
			const char* assetFolder = nullptr;
			std::optional<std::string> drop;
			bool visible = true;
			bool editing = false;
			bool textCommit = false;
			bool choicesOpen = false;
			std::function<std::vector<Choice>(IGameObject*)> choiceSource;
			std::function<bool(IGameObject*, const PropertyValue&)> acceptValue;
			int floatColorChannels = 0;
			std::string historyKey;
		};

		struct Action
		{
			InspectorPanel* panel;
			IGameObject* object;
			std::string label;
			std::string help;
			std::function<bool(IGameObject*)> run;
			bool disabled = false;
			std::function<bool(IGameObject*)> available;
		};

		struct Section
		{
			InspectorPanel* panel;
			std::string name;
			std::size_t slot;
			IGameObject* component = nullptr;
			std::vector<Field> fields;
			std::vector<Section> sections;
			std::vector<Action> actions;
			std::string help;
			std::string status;
			std::string statusHelp;
			std::function<bool()> layoutChanged;
			bool hidden = false;
		};

		struct Model
		{
			int serial = -1;
			Actor* actor = nullptr;
			Widget* widget = nullptr;
			std::vector<IGameObject*> components;
			std::string className;
			std::vector<Field> header;
			std::vector<Section> sections;
			std::vector<std::string> addClasses;
			std::size_t addSlot = 0;
			std::size_t slotCount = 0;
			std::int64_t viewId = 0;
			IGameObject* remove = nullptr;
			bool seeded = false;
			bool rebuild = false;
		};

		std::unique_ptr<Model> MakeModel(int _serial, Actor* _actor, Widget* _widget, std::vector<IGameObject*> _components);
		Field& AddField(Model& _model, std::vector<Field>& _fields, IGameObject& _object, PropertyInfo _property,
			std::function<std::vector<Choice>(IGameObject*)> _choices = {});
		void AddReflectedFields(Model& _model, Section& _section, IGameObject& _object);
		void AddMaterial(Model& _model, Section& _parent, IGameObject& _object);
		void AddEventProperty(Model& _model, Section& _parent, IGameObject& _object, const PropertyInfo& _property);
		void AddInputContexts(Model& _model, Section& _parent, IGameObject& _object, const PropertyInfo& _property);
		void AddCalls(Model& _model, Section& _parent, IGameObject& _object, const PropertyInfo& _property,
			std::optional<std::size_t> _binding, bool _actionValue);
		void SeedSection(VekaContext* _context, const Section& _section);
		bool LayoutChanged(const Section& _section) const;
		void SetChoices(Field& _field);
		bool OwnerAlive(const Model& _model) const;
		bool ObjectAlive(IGameObject* _object) const;
		bool Editable(const Field& _field) const;
		bool SyncField(Field& _field);
		bool SyncSection(Section& _section);
		bool ApplySection(Section& _section);
		void WriteState(const Field& _field);
		PropertyValue ReadState(const Field& _field) const;
		bool ApplyField(Field& _field);
		bool ApplyComponents();
		VekaElement* BuildField(Field& _field);
		VekaElement* BuildSection(Section& _section);
		static PropertyInfo Property(std::string _name, PropertyType _type, std::string _help,
			std::function<PropertyValue(IGameObject*)> _read, std::function<void(IGameObject*, const PropertyValue&)> _write);
		static VekaColor ParseShaderColor(const std::string& _value);
		static std::string ShaderColorText(VekaColor _color, int _channels);
		static VekaElement* BuildChoices(Slot& _slot, const char* _title, const char* _search,
			const std::vector<const char*>& _labels, std::int64_t _first, bool _disabled);
		static void EditingChanged(VekaContext*, bool _editing, void* _user);
		static void SubmitText(VekaContext*, void* _user);
		static bool AcceptDrop(const VekaDragItem* _items, std::size_t _count, float, float, void* _user);
		static void DropAsset(VekaContext*, const VekaDragItem* _items, std::size_t _count, float, float, void* _user);
		static void RemoveComponent(VekaContext*, void* _user);
		static void QueueAction(VekaContext*, void* _user);

		EditorContext& context;
		std::int64_t nextViewId = 0;
		std::deque<Slot> slots;
		std::unique_ptr<Model> model;
		// Native view actions still refer to the outgoing model until the next render.
		std::unique_ptr<Model> previous;
		Action* pendingAction = nullptr;
	};
}
