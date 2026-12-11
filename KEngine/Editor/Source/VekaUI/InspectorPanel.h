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
		};

		struct Section
		{
			InspectorPanel* panel;
			std::string name;
			std::size_t slot;
			IGameObject* component = nullptr;
			std::vector<Field> fields;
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
		};

		std::unique_ptr<Model> MakeModel(int _serial, Actor* _actor, Widget* _widget, std::vector<IGameObject*> _components);
		void AddField(Model& _model, std::vector<Field>& _fields, IGameObject& _object, PropertyInfo _property);
		void AddReflectedFields(Model& _model, Section& _section, IGameObject& _object);
		void SetChoices(Field& _field);
		bool OwnerAlive(const Model& _model) const;
		bool Editable(const Field& _field) const;
		bool SyncField(Field& _field);
		void WriteState(const Field& _field);
		PropertyValue ReadState(const Field& _field) const;
		bool ApplyField(Field& _field);
		bool ApplyComponents();
		VekaElement* BuildField(Field& _field);
		static VekaElement* BuildChoices(Slot& _slot, const char* _title, const char* _search,
			const std::vector<const char*>& _labels, std::int64_t _first, bool _disabled);
		static void EditingChanged(VekaContext*, bool _editing, void* _user);
		static void SubmitText(VekaContext*, void* _user);
		static bool AcceptDrop(const VekaDragItem* _items, std::size_t _count, float, float, void* _user);
		static void DropAsset(VekaContext*, const VekaDragItem* _items, std::size_t _count, float, float, void* _user);
		static void RemoveComponent(VekaContext*, void* _user);

		EditorContext& context;
		std::int64_t nextViewId = 0;
		std::deque<Slot> slots;
		std::unique_ptr<Model> model;
		// Native view actions still refer to the outgoing model until the next render.
		std::unique_ptr<Model> previous;
	};
}
