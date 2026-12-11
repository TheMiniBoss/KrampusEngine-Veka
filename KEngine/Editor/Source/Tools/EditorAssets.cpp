#include "EditorAssets.h"
#include "EditorTools.h"
#include "EditorScene.h"
#include "EditorBuild.h"
#include "ContentInternal.h"
#include "Core/ContentPath.h"
#include "Core/ObjectAsset.h"
#include "../Module/AssetPlacement.h"
#include <imgui.h>

using namespace Krampus;

void Krampus::OpenAsset(EditorContext& _context, const std::filesystem::path& _file)
{
	LOG(VerbosityType::Log, "Content: open " + _file.generic_string());
	const std::string _extension = ContentInternal::LowerExtension(_file);
	const std::string _name = ContentPath::AssetNameOf(_file);

	if (_extension == ".ka7")									RequestOpenScene(_context, _file);
	else if (ContentInternal::IsScriptFile(_file))				OpenSolution(_file);
	else if (_extension == ".kshape")							OpenShapeEditor(_name);
	else if (_extension == ".kcurve")							OpenCurveEditor(_name);
	else if (_extension == ".kinputaction")						OpenInputMappingEditor(_name, "");
	else if (_extension == ".kinputcontext")					OpenInputMappingEditor("", _name);
	else if (_extension == ".frag" || _extension == ".vert")	OpenShaderEditor(_name);
	else if (_extension == ".kanim")							OpenAnimationFile(_name);
	else if (_extension == ".kanimgraph")						OpenAnimationGraphFile(_name);
	else if (_extension == ObjectAsset::PARTICLES || _extension == ObjectAsset::MATERIAL || _extension == ObjectAsset::DATA)
																OpenObjectAsset(_name, _extension);
	else														ContentInternal::OpenWithSystem(_file);
}

std::filesystem::path Krampus::DraggedAsset()
{
	const ImGuiPayload* _payload = ImGui::GetDragDropPayload();
	if (!_payload || !_payload->IsDataType(DRAG_ASSET)) return { };
	return std::filesystem::path(static_cast<const char*>(_payload->Data));
}

bool Krampus::AcceptAssetDrop(std::string& _name, std::initializer_list<const char*> _extensions)
{
	return AcceptAssetDrop(_name, std::vector<std::string>(_extensions.begin(), _extensions.end()));
}

bool Krampus::AcceptAssetDrop(std::string& _name, const std::vector<std::string>& _extensions)
{
	// Only a file of the right kind lights the target up.
	const std::string _extension = ContentInternal::LowerExtension(DraggedAsset());
	if (_extension.empty() || std::find(_extensions.begin(), _extensions.end(), _extension) == _extensions.end()) return false;

	bool _dropped = false;
	if (ImGui::BeginDragDropTarget())
	{
		if (const ImGuiPayload* _payload = ImGui::AcceptDragDropPayload(DRAG_ASSET))
		{
			_name = ContentPath::AssetNameOf(std::filesystem::path(static_cast<const char*>(_payload->Data)));
			_dropped = true;
		}
		ImGui::EndDragDropTarget();
	}
	return _dropped;
}

bool Krampus::DrawFilePicker(EditorContext& _context, const char* _label, std::string& _name, const char* _extension, const char* _emptyChoice)
{
	bool _changed = false;
	ImGui::PushID(_label);
	const float _edit = ImGui::CalcTextSize("Edit").x + ImGui::GetStyle().FramePadding.x * 2.f;
	ImGui::SetNextItemWidth(std::max(60.f, ImGui::CalcItemWidth() - _edit - ImGui::GetStyle().ItemInnerSpacing.x));
	const ContentPath::Kind* _kind = ContentPath::KindOf(std::string("x") + _extension);
	const std::string _folder = _kind ? _kind->folder : "";
	if (ImGui::BeginCombo("##file", _name.empty() ? _emptyChoice : _name.c_str(), ImGuiComboFlags_HeightLarge))
	{
		if (ImGui::Selectable(_emptyChoice, _name.empty())) { _name.clear(); _changed = true; }
		for (const std::string& _file : ContentPath::List(_folder, { _extension }))
		{
			const std::string _choice = std::filesystem::path(_file).replace_extension().generic_string();
			if (ImGui::Selectable(_choice.c_str(), _choice == _name)) { _name = _choice; _changed = true; }
		}
		ImGui::EndCombo();
	}
	ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
	ImGui::BeginDisabled(_name.empty());
	if (ImGui::Button("Edit")) OpenAsset(_context, ContentPath::Resolve(_folder, _name + _extension));
	ImGui::EndDisabled();
	if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Opens the file in its editor.");
	ImGui::SameLine(0.f, ImGui::GetStyle().ItemInnerSpacing.x);
	ImGui::TextUnformatted(_label);
	ImGui::PopID();
	return _changed;
}

Actor* Krampus::SpawnFromAsset(EditorContext& _context, const std::filesystem::path& _file, const FVector2& _position)
{
	const auto* _kind = ContentPath::KindOf(_file);
	if (_kind && std::string_view(_kind->folder) == "Scenes")
	{
		RequestOpenScene(_context, _file);
		return nullptr;
	}
	return SpawnAssetActor(_context, _file, _position);
}
