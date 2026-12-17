#pragma once

#include "Core/Layer.h"
#include "EditorSettings.h"
#include "Notifications.h"
#include "Utilities/Math/Transform.h"
#include "ViewportSettings.h"
#include <veka.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Krampus
{
	class CameraComponent;
	class Engine;
	class ConsolePanel;
	class InspectorPanel;
	class NetworkPanel;
	class ProfilerPanel;
	class ITransformable;
	class Widget;
	class ClassInfo;

	class EditorLayer final : public Layer
	{
	public:
		explicit EditorLayer(Engine* _engine);
		~EditorLayer() override;

		void OnAttach() override;
		void OnDetach() override;
		void OnUpdate(const Float& _deltaTime) override;
		Bool OnEvent(const sf::Event& _event) override;
		void OnRender(Window& _window) override;
		Bool BlocksInput() const override { return !context.playing; }
		bool IsReady() const { return host != nullptr; }

	private:
		struct PanelAction
		{
			EditorLayer* editor;
			const char* id;
		};

		struct ViewportToggle
		{
			const char* label;
			const char* tooltip;
			Bool* value;
			const char* group = nullptr;
			std::array<std::optional<bool>, 3> presetValues{};
			bool inGridMenu = false;
			VekaState* state = nullptr;
		};

		struct SelectionBox
		{
			sf::Vector2f start;
			sf::Vector2f end;
			std::uint32_t modifiers;
		};

		struct Measurement
		{
			FVector2 start;
			FVector2 end;
		};

		struct MeasurementDrag
		{
			Measurement line;
			std::optional<std::size_t> index;
			bool movesStart = false;
		};

		struct BillboardTexture
		{
			std::shared_ptr<sf::Texture> source;
			VekaTexture* image = nullptr;
		};

		struct ContentEntry
		{
			EditorLayer* editor;
			std::filesystem::path path;
			bool folder;
			bool thumbnailRequested = false;
			bool thumbnailAttempted = false;
			BillboardTexture thumbnail;
		};

		struct HierarchyRow
		{
			EditorLayer* editor;
			int serial;
			int parent = -1;
			Actor* actor = nullptr;
			Widget* widget = nullptr;
			std::uint64_t actorId = 0;
			std::string name;
			std::string className;
			bool hidden = false;
			bool locked = false;
			bool attached = false;
			bool operator==(const HierarchyRow&) const = default;
		};

		struct HierarchyTree
		{
			std::vector<HierarchyRow> rows;
			std::vector<int32_t> parents;
			std::unique_ptr<bool[]> expanded;
		};

		struct HierarchyClassAction
		{
			EditorLayer* editor;
			ClassInfo* type;
			bool widget;
		};

		struct AssetPlacement
		{
			std::filesystem::path file;
			sf::Vector2f pointer;
		};

		struct ResolutionControls
		{
			VekaState* popover = nullptr;
			VekaState* show = nullptr;
			VekaState* preset = nullptr;
			VekaState* width = nullptr;
			VekaState* height = nullptr;
			VekaState* safeArea = nullptr;
			VekaState* camera = nullptr;
		};

		struct ResolutionFrame
		{
			sf::FloatRect world;
			sf::Vector2f pixels;
			const CameraComponent* camera;
		};

		struct CameraBookmark
		{
			sf::Vector2f center;
			float zoom;
			std::string name;
		};

		struct BookmarkSlot
		{
			EditorLayer* editor = nullptr;
			int index = 0;
		};

		enum class GizmoMode { All, Move, Rotate, Scale, Select };
		enum class GizmoHandle { None, MoveX, MoveY, MoveFree, Ring, ScaleX, ScaleY, ScaleAll };

		struct GizmoGeometry
		{
			FVector2 pivot;
			sf::Vector2f origin;
			sf::Vector2f x;
			sf::Vector2f y;
			sf::Vector2f scaleX;
			sf::Vector2f scaleY;
			sf::Vector2f scaleAll;
			float arrowLength;
			float ringRadius;
			float scaleReach;
			float axisAngle;
			bool move;
			bool rotate;
			bool scale;
		};

		struct SnapLock
		{
			bool active = false;
			float value = 0.f;
			int edge = 0;
			float spanLow = 0.f;
			float spanHigh = 0.f;
		};

		struct SnapGuide
		{
			FVector2 start;
			FVector2 end;
			std::string label;
			bool gap = false;
		};

		struct GizmoDrag
		{
			GizmoHandle handle;
			GizmoGeometry geometry;
			sf::Vector2f start;
			sf::Vector2f pointer;
			FVector2 startWorld;
			Transform leader;
			int serial;
			int pivotMode;
			sf::FloatRect bounds;
			std::vector<std::pair<Actor*, Transform>> actors;
			Widget* widget = nullptr;
			std::vector<std::uint64_t> previousSelection;
			std::optional<std::uint64_t> previousLeader;
			float lastAngle = 0.f;
			float angle = 0.f;
			bool recorded = false;
			bool duplicated = false;
			SnapLock lockX;
			SnapLock lockY;
			std::vector<SnapGuide> guides;
			std::string note;
		};

		static void Setup(VekaContext* _context, void* _user);
		static VekaElement* Body(VekaContext* _context, void* _user);
		static void ShowPanel(VekaContext* _context, void* _user);
		static void ResetLayout(VekaContext* _context, void* _user);
		static void Quit(VekaContext* _context, void* _user);
		static void NewScene(VekaContext*, void* _user);
		static void BrowseScenes(VekaContext*, void* _user);
		static void SaveScene(VekaContext*, void* _user);
		static void SaveSceneAs(VekaContext*, void* _user);
		static void ApplyWindowCommand(VekaWindowCommand _command, void* _user);
		static void TogglePlay(VekaContext* _context, void* _user);
		static void ToggleGamePause(VekaContext* _context, void* _user);
		static void AdvanceGameFrame(VekaContext* _context, void* _user);
		static void Undo(VekaContext*, void* _user);
		static void Redo(VekaContext*, void* _user);
		static std::uint32_t GizmoCursor(float _x, float _y, void* _user);
		static bool CanOpenViewportContext(float, float, void* _user);
		static void PictureGeometry(VekaContext*, float _x, float _y, float _width, float _height, void* _user);
		static void ViewportGeometry(VekaContext*, float, float, float _width, float _height, void* _user);
		static void GameGeometry(float _x, float _y, float _width, float _height, void* _user);
		static void Pan(VekaContext*, const VekaDragValue* _drag, void* _user);
		static void EndPan(VekaContext*, const VekaDragValue* _drag, void* _user);
		static void SelectInViewport(VekaContext*, const VekaDragValue* _drag, void* _user);
		static void EndViewportSelection(VekaContext*, const VekaDragValue* _drag, void* _user);
		static void OpenViewportContext(VekaContext*, float _x, float _y, void* _user);
		static void FocusViewport(VekaContext*, void* _user);
		static void FrameScene(VekaContext*, void* _user);
		static void Wheel(VekaContext*, float _x, float _y, float _dx, float _dy, std::uint32_t _phase, void* _user);
		static void ViewportHover(VekaContext*, bool _hovering, float _x, float _y, void* _user);
		static void ResetCamera(VekaContext*, void* _user);
		static void ResetZoom(VekaContext*, void* _user);
		static void ToggleResolutionControls(VekaContext* _context, void* _user);
		static void SetBookmark(VekaContext*, void* _user);
		static void GoToBookmark(VekaContext*, void* _user);
		static void BeginBookmarkRename(VekaContext* _context, void* _user);
		static void FinishBookmarkRename(VekaContext* _context, void* _user);
		static void CancelBookmarkRename(VekaContext* _context, void* _user);
		static void DeleteBookmark(VekaContext*, void* _user);
		static void NextBookmark(VekaContext*, void* _user);
		static void PreviousBookmark(VekaContext*, void* _user);
		static void ToggleIsolation(VekaContext*, void* _user);
		static void ToggleImmersiveViewport(VekaContext*, void* _user);
		static void ToggleMeasureTool(VekaContext*, void* _user);
		static void ToggleHudEditing(VekaContext*, void* _user);
		static void EscapeViewportMode(VekaContext*, void* _user);
		static void DrawViewportGuides(VekaCanvasCtx* _canvas, float _width, float _height, void* _user);

		VekaElement* WithAppCommands(VekaElement* _body);
		VekaElement* BuildTitleBar();
		VekaElement* BuildDock();
		VekaElement* BuildHistoryPanel();
		VekaElement* BuildHierarchyPanel();
		VekaElement* BuildHierarchyRename(VekaElement* _body);
		void UpdateHierarchy();
		void SelectHierarchyRow(const HierarchyRow& _row, std::uint32_t _modifiers);
		void ReparentHierarchyRow(const HierarchyRow& _item, const HierarchyRow* _target);
		std::optional<HierarchyRow> DecodeHierarchyDrag(const VekaDragItem* _items, std::size_t _count) const;
		bool HierarchyRowAlive(const HierarchyRow& _row) const;
		bool HandleHierarchyShortcut(const sf::Event::KeyPressed& _key);
		static VekaElement* BuildHierarchyRow(VekaContext*, std::size_t _index, void* _user);
		static void HierarchyGeometry(VekaContext*, float _x, float _y, float _width, float _height, void* _user);
		static void ClickHierarchyRow(VekaContext*, float, float, std::uint32_t, void* _user);
		static void FrameHierarchyRow(VekaContext*, float, float, std::uint32_t, void* _user);
		static void AddHierarchyObject(VekaContext*, void* _user);
		static void BeginHierarchyRename(VekaContext*, void* _user);
		static void FinishHierarchyRename(VekaContext*, void* _user);
		static void CancelHierarchyRename(VekaContext*, void* _user);
		static void DeleteHierarchyRow(VekaContext*, void* _user);
		static void DeleteHierarchySelection(VekaContext*, void* _user);
		static void ToggleHierarchyHidden(VekaContext*, void* _user);
		static void ToggleHierarchyLocked(VekaContext*, void* _user);
		static void UnparentHierarchyRow(VekaContext*, void* _user);
		static bool CanDropOnHierarchyRow(const VekaDragItem* _items, std::size_t _count, float, float, void* _user);
		static void DropOnHierarchyRow(VekaContext*, const VekaDragItem* _items, std::size_t _count, float, float, void* _user);
		static void DropOnHierarchyRoot(VekaContext*, const VekaDragItem* _items, std::size_t _count, float, float, void* _user);
		VekaElement* BuildContentPanel();
		void UpdateContent();
		void ClearContentThumbnails();
		static void RequestContentThumbnail(VekaContext*, float, float, float _width, float _height, void* _user);
		static void EnterContentFolder(VekaContext*, void* _user);
		static void ParentContentFolder(VekaContext*, void* _user);
		static void RefreshContentFolder(VekaContext*, void* _user);
		VekaElement* BindAssetDrop(VekaElement* _picture);
		void PlaceContentAsset(VekaContext* _cx, const VekaDragItem* _items, std::size_t _count, FVector2 _position);
		static void MoveAssetDrop(VekaContext*, const VekaDragItem* _items, std::size_t _count, float _x, float _y, void* _user);
		static void TargetAssetDrop(VekaContext*, bool _targeted, void* _user);
		static void DropAsset(VekaContext*, const VekaDragItem* _items, std::size_t _count, float _x, float _y, void* _user);
		static void CancelAssetDrop(VekaContext*, void* _user);
		void ClearAssetPlacement();
		void UpdateAssetPreview();
		void DrawAssetPreview(VekaCanvasCtx* _canvas, float _width, float _height) const;
		enum class SceneAction { None, Open, New, Quit };
		enum class SceneDialog { None, Browse, SaveAs, Confirm };
		struct SceneChoice { EditorLayer* editor; std::filesystem::path path; std::string label; };

		bool CanEditScene() const;
		void SetSceneDialog(VekaContext*, SceneDialog _dialog);
		void RequestSceneAction(VekaContext*, SceneAction _action, std::filesystem::path _path = {});
		void ApplySceneAction(VekaContext*);
		bool WriteScene(const std::filesystem::path& _path);
		VekaElement* BuildSceneDialog(VekaElement* _body);
		static void OpenSceneChoice(VekaContext*, void* _user);
		static void SaveAndContinue(VekaContext*, void* _user);
		static void DiscardAndContinue(VekaContext*, void* _user);
		static void CommitSceneName(VekaContext*, void* _user);
		static void CancelSceneDialog(VekaContext*, void* _user);
		VekaElement* BuildStatusBar() const;
		VekaElement* BuildViewport();
		VekaElement* BuildViewportToolbar();
		VekaElement* BuildViewportModes();
		VekaElement* BuildIsolationBar();
		VekaElement* BuildImmersiveBar();
		VekaElement* BuildMeasureBar();
		VekaElement* BuildHudEditingBar();
		VekaElement* BuildOverlayControls();
		VekaElement* BuildZoomControls();
		VekaElement* BuildResolutionControls();
		VekaElement* BuildBookmarkMenu();
		VekaElement* BuildBookmarkRename(VekaElement* _body);
		VekaElement* BuildPlayControls();
		void LoadLayout();
		void RefreshStatus();
		void UpdateHistoryPanel();
		void SaveLayout();
		void ReleaseHost();
		void AttachWindowFrame();
		void DetachWindowFrame();
		void SyncWindowFrame();
		bool Resize(sf::Vector2u _size);
		void UpdateCursor();
		void CaptureViewport();
		void UpdateViewportSettings();
		void SetupResolutionControls(VekaContext* _context);
		void UpdateResolutionSettings();
		std::vector<const CameraComponent*> ResolutionCameras() const;
		std::optional<ResolutionFrame> GetResolutionFrame() const;
		void DrawResolutionFrame(VekaCanvasCtx* _canvas, float _width, float _height) const;
		void UpdateBookmarks();
		bool HandleCameraShortcut(const sf::Event::KeyPressed& _key);
		bool SaveBookmark(int _slot, std::optional<CameraBookmark> _bookmark);
		void CycleBookmark(int _direction);
		void UpdateViewportSelection();
		void UpdateIsolation();
		void ApplyIsolation();
		void ClearIsolation();
		bool ImmersiveShortcutAvailable() const;
		bool HandleImmersiveShortcut(const sf::Event::KeyPressed& _key);
		void UpdateMeasureScene();
		void CloseMeasureTool();
		void CancelMeasurement();
		void BeginMeasurement(sf::Vector2f _pointer, std::uint32_t _modifiers);
		void MoveMeasurement(sf::Vector2f _pointer, std::uint32_t _modifiers);
		void FinishMeasurement(sf::Vector2f _pointer, std::uint32_t _modifiers);
		void RemoveMeasurement(sf::Vector2f _pointer);
		FVector2 SnapViewportPoint(sf::Vector2f _pointer, bool _shift) const;
		void DrawMeasurements(VekaCanvasCtx* _canvas, float _width, float _height) const;
		void CloseHudEditing();
		Widget* SelectedHudWidget() const;
		Widget* HudWidgetAt(sf::Vector2f _pointer) const;
		sf::FloatRect HudViewport() const;
		FVector2 HudWorldPoint(sf::Vector2f _pointer) const;
		sf::Vector2f HudScreenPoint(FVector2 _point) const;
		void DrawHudSelection(VekaCanvasCtx* _canvas) const;
		void CancelViewportSelection();
		void FrameActors(bool _selectedOnly);
		void UpdateBillboardTextures();
		void DrawBillboards(VekaCanvasCtx* _canvas) const;
		void DrawViewportSelection(VekaCanvasCtx* _canvas) const;
		std::size_t DrawWorldOverlays(VekaCanvasCtx* _canvas, float _pointsPerUnit) const;
		void DrawSelectionDistances(VekaCanvasCtx* _canvas) const;
		VekaElement* BuildGizmoToolbar(bool _overflow);
		void DrawGizmo(VekaCanvasCtx* _canvas) const;
		std::optional<GizmoGeometry> GetGizmo() const;
		ITransformable* GizmoTarget() const;
		GizmoHandle HitGizmo(const GizmoGeometry& _geometry, sf::Vector2f _pointer) const;
		bool BeginGizmoDrag(const VekaDragValue& _value);
		void UpdateGizmoDrag(const VekaDragValue& _value);
		void FinishGizmoDrag(bool _cancel);
		void UpdateGizmoMode();
		std::optional<sf::FloatRect> ActorBounds(const std::vector<Actor*>& _actors) const;
		sf::FloatRect BoundsOfActor(Actor& _actor) const;
		FVector2 SnapGizmoMove(GizmoDrag& _drag, const FVector2& _move, bool _axisX, bool _axisY) const;
		std::vector<Actor*> ActorsUnder(sf::Vector2f _point, bool _locked) const;
		std::vector<Actor*> ActorsInside(const SelectionBox& _box) const;
		sf::FloatRect BillboardBounds(Actor& _actor) const;
		FVector2 ViewportWorldPoint(sf::Vector2f _point) const;
		sf::Vector2f ViewportScreenPoint(FVector2 _point) const;
		void UpdateCamera();
		void CancelPan();
		float ClampZoom(float _zoom) const;
		void AimCamera(sf::Vector2f _center, float _zoom);
		void SetPictureBounds(float _x, float _y, float _width, float _height);

		Engine& engine;
		sf::RenderWindow& window;
		std::uint64_t windowContextId = 0;
		bool customWindowFrame = false;
		EditorSettings editorSettings;
		ViewportSettings viewportSettings;
		std::array<ViewportToggle, 20> viewportToggles{{
			{ "Grid", "Draw the grid in the editor view.", &editorSettings.showGrid, "Scene", { true, false, true }, true },
			{ "Adaptive Grid", "Space the grid lines further apart when zooming out.", &viewportSettings.gridAdaptive, nullptr, {}, true },
			{ "Axes and Origin", "Draw the world axes and mark the origin.", &viewportSettings.showAxes, "Scene", { true, false, true }, true },
			{ "Pixel Perfect", "Use exact pixel zoom steps and nearest-neighbor sampling.", &viewportSettings.pixelPerfect, nullptr, {}, true },
			{ "Pixel Grid", "Draw each pixel when zoomed in with Pixel Perfect enabled.", &viewportSettings.pixelGrid, nullptr, {}, true },
			{ "Actor Icons", "Show the billboard icons for actors in the scene.", &editorSettings.showBillboards, "Scene", { true, false, true } },
			{ "Navigation", "Show navigation meshes, links and paths.", &editorSettings.showNavigation, "Scene" },
			{ "Camera Frames", "Draw the frame of each scene camera.", &viewportSettings.showCameras, "Scene", { true, false, true } },
			{ "Audio Zones", "Draw the full-volume and half-volume ranges of spatial sounds.", &viewportSettings.showAudioZones, "Scene", { false, false, true } },
			{ "Gizmo", "Show the move, rotate and scale handles.", &editorSettings.showGizmo, "Selection", { true, true, true } },
			{ "Selection Outlines", "Draw outlines around selected actors.", &viewportSettings.showSelectionOutline, "Selection", { true, true, true } },
			{ "Hover Outline", "Draw the outline and name of the actor under the pointer.", &viewportSettings.showHoverOutline, "Selection", { true, false, true } },
			{ "Names", "Show the name of every visible actor.", &viewportSettings.showActorNames, "Actors", { false, false, true } },
			{ "Pivots", "Mark each visible actor's position with a cross.", &viewportSettings.showPivots, "Actors", { false, false, true } },
			{ "Bounds", "Draw the bounding box of each visible actor with a sprite.", &viewportSettings.showBounds, "Actors", { false, false, true } },
			{ "Smart Guides", "Show alignments and equal gaps while moving actors.", &viewportSettings.smartGuides, "Precision", { true, std::nullopt, std::nullopt } },
			{ "Distances (Alt)", "Hold Alt to show distances from the selection to the hovered actor or the origin.", &viewportSettings.showDistances, "Precision", { true, std::nullopt, true } },
			{ "Resolution Frame", "Show the game frame at the chosen preview resolution.", nullptr, "Precision" },
			{ "Help and Coordinates", "Show navigation shortcuts and the pointer's world coordinates.", &viewportSettings.showHints, "Viewport", { true, false, true } },
			{ "Performance Stats", "Show frame rate, Viewport render time and actor counts.", &viewportSettings.showStats, "Viewport", { false, false, true } },
		}};
		EditorContext context;
		std::unique_ptr<ConsolePanel> console;
		std::unique_ptr<InspectorPanel> inspector;
		std::unique_ptr<NetworkPanel> network;
		Notifications notifications;
		std::unique_ptr<ProfilerPanel> profiler;
		VekaHost* host = nullptr;
		VekaState* layout = nullptr;
		VekaState* focusedPanel = nullptr;
		VekaState* historySelection = nullptr;
		int historyStep = 0;
		bool historyEnabled = false;
		VekaState* gizmoTool = nullptr;
		VekaState* gizmoLocal = nullptr;
		VekaState* gizmoPivot = nullptr;
		VekaState* gizmoGridSnap = nullptr;
		VekaState* gizmoObjectSnap = nullptr;
		VekaState* gizmoRotationSnap = nullptr;
		VekaState* gizmoScaleSnap = nullptr;
		ResolutionControls resolutionControls;
		VekaState* zoomOpen = nullptr;
		VekaState* zoomValue = nullptr;
		VekaState* overlaysOpen = nullptr;
		VekaState* overlayFilter = nullptr;
		VekaState* bookmarkRenameOpen = nullptr;
		VekaState* bookmarkRenameText = nullptr;
		VekaState* sceneDialogOpen = nullptr;
		VekaState* sceneFileName = nullptr;
		VekaState* hierarchyFilter = nullptr;
		VekaState* hierarchySelection = nullptr;
		VekaState* hierarchyReveal = nullptr;
		VekaState* hierarchyRenameOpen = nullptr;
		VekaState* hierarchyRenameText = nullptr;
		VekaState* hierarchyRenameFocus = nullptr;
		std::vector<HierarchyClassAction> hierarchyClasses;
		std::unique_ptr<HierarchyTree> hierarchyTree;
		std::unique_ptr<HierarchyTree> previousHierarchyTree;
		std::optional<HierarchyRow> renamingHierarchyRow;
		std::string lastHierarchyFilter;
		std::int64_t lastHierarchySelection = -1;
		sf::FloatRect hierarchyBounds;
		std::uint32_t hierarchyModifiers = 0;
		bool hierarchyKeyboardFocus = false;
		bool hierarchyRowTapped = false;
		std::filesystem::path contentFolder = CONTENT_DIRECTORY;
		std::vector<ContentEntry> contentEntries;
		bool contentNeedsRefresh = true;
		std::string contentError;
		std::optional<AssetPlacement> assetPlacement;
		std::filesystem::path assetPreviewFile;
		BillboardTexture assetPreviewTexture;
		SceneDialog sceneDialog = SceneDialog::None;
		SceneAction sceneAction = SceneAction::None;
		int stagedSceneSerial = -1;
		std::vector<SceneChoice> sceneChoices;
		std::string sceneDialogError;
		std::array<BookmarkSlot, 9> bookmarkSlots{};
		std::array<std::optional<CameraBookmark>, 9> bookmarks;
		std::string bookmarkScene;
		int lastBookmark = -1;
		int renamingBookmark = -1;
		sf::Texture overlay;
		sf::Texture viewportTexture;
		VekaTexture* viewportImage = nullptr;
		sf::FloatRect pictureBounds;
		sf::Vector2f viewportArea;
		std::optional<sf::Vector2f> viewportPointer;
		std::optional<SelectionBox> selectionBox;
		std::optional<std::uint64_t> contextActor;
		bool primaryGesture = false;
		std::unordered_set<std::uint64_t> isolationRoots;
		std::filesystem::path isolationScene;
		bool immersiveViewport = false;
		bool isolationKeyHeld = false;
		bool immersiveKeyHeld = false;
		bool measureKeyHeld = false;
		bool measureTool = false;
		bool hudEditing = false;
		bool measureShift = false;
		std::filesystem::path measureScene;
		std::vector<Measurement> measurements;
		std::optional<MeasurementDrag> measurementDrag;
		GizmoMode gizmoMode = GizmoMode::All;
		std::optional<GizmoDrag> gizmoDrag;
		Actor* hoveredActor = nullptr;
		double hoveredSince = 0.0;
		std::unordered_map<std::string, BillboardTexture> billboardTextures;
		bool viewportChanged = false;
		bool altHeld = false;
		bool textInputActive = false;
		float viewportMilliseconds = 0.f;
		bool spaceHeld = false;
		bool panWithPrimary = false;
		std::uint32_t panButton = 0;
		sf::Vector2f panTranslation;
		sf::Vector2f panVelocity;
		bool throwingCamera = false;
		bool glidingCamera = false;
		std::optional<sf::Vector2f> zoomAnchor;
		sf::Vector2f zoomOffset;
		sf::Vector2f goalCenter;
		float goalZoom = 1.f;
		bool hasOverlay = false;
		std::array<std::optional<sf::Cursor>, VEKA_CURSOR_CROSSHAIR + 1> cursors;
		std::optional<VekaCursor> currentCursor;
		bool cursorNeedsUpdate = false;
		std::vector<PanelAction> panelActions;
		std::string lastLayout;
		std::string sceneName;
		std::size_t actorCount = 0;
		int fps = 0;
		double nextFpsUpdate = 0.0;
		double now = 0.0;
	};
}
