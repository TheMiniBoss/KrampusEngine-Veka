#include "EditorLayer.h"

using namespace Krampus;

void EditorLayer::UpdateHistoryPanel()
{
	auto& _history = context.history;
	const int _current = _history.UndoCount();
	const std::int64_t _requested = veka_state_get_int(nullptr, historySelection);
	if (_current == historyStep && _requested != _current &&
		_requested >= 0 && _requested <= _current + _history.RedoCount() && !context.playing && !gizmoDrag)
	{
		const int _offset = static_cast<int>(_requested) - _current;
		viewportChanged |= _offset < 0 ? _history.Undo(context, -_offset) : _history.Redo(context, _offset);
	}

	historyStep = _history.UndoCount();
	if (_requested != historyStep) veka_state_set_int(nullptr, historySelection, historyStep);
	const bool _enabled = !context.playing && !gizmoDrag && (_history.CanUndo() || _history.CanRedo());
	viewportChanged |= _enabled != historyEnabled;
	historyEnabled = _enabled;
}

VekaElement* EditorLayer::BuildHistoryPanel()
{
	const auto _done = context.history.UndoLabels();
	const auto _undone = context.history.RedoLabels();
	std::vector<VekaElement*> _rows;
	_rows.reserve(1 + _done.size() + _undone.size());
	_rows.push_back(veka_id(veka_help(veka_text("Start"), "The scene before the oldest retained edit."), 0));
	for (const auto& _label : _done)
		_rows.push_back(veka_id(veka_text(_label.c_str()), static_cast<std::int64_t>(_rows.size())));
	for (const auto& _label : _undone)
	{
		auto* _labelView = veka_foreground_paint(veka_text(_label.c_str()), veka_token("Label", VEKA_HIERARCHY_SECONDARY));
		_rows.push_back(veka_id(veka_help(_labelView, "Undone. Select to redo through this edit."), static_cast<std::int64_t>(_rows.size())));
	}
	auto* _list = veka_list(historySelection, _rows.data(), _rows.size());
	_list = veka_default_scroll_anchor(_list, 0.f, 1.f);
	_list = veka_disabled(_list, !historyEnabled);
	if (!context.playing) return _list;
	VekaElement* _parts[]{ veka_padding(veka_text("Stop Play to restore a history step."), 6.f), _list };
	return veka_vstack(4.f, _parts, std::size(_parts));
}
