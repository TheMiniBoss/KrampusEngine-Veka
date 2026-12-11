#include "AssetPlacement.h"
#include "EditorContext.h"
#include "Core/ContentPath.h"
#include "Reflection/Reflection.h"
#include "Actors/Actor.h"
#include "Components/SpriteComponent.h"
#include "Graphics/Resources/AnimationAsset.h"
#include "GameFramework/Level.h"

using namespace Krampus;

namespace
{
	// Gives a value to a property the way the Inspector does (the setter runs).
	void SetProperty(Krampus::ClassInfo& _class, IGameObject* _object, const std::string& _name, const PropertyValue& _value)
	{
		for (const PropertyInfo* _property : _class.GetProperties())
			if (_property->name == _name) { _property->set(_object, _value); return; }
		LOG_WARNING("Content drop: " + _class.name + " has no property " + _name);
	}

	Component* AddComponent(Actor& _actor, const char* _className)
	{
		ClassInfo* _class = ClassRegistry::Find(_className);
		return _class && _class->componentFactory ? _class->componentFactory(&_actor) : nullptr;
	}
}

Actor* Krampus::SpawnAssetActor(EditorContext& _context, const std::filesystem::path& _file, const FVector2& _position)
{
	const ContentPath::Kind* _kind = ContentPath::KindOf(_file);
	const std::string _folder = _kind ? _kind->folder : "";
	const bool _sprite = _folder == "Textures" || _folder == "Shapes" || _folder == "Animations";
	if (!_sprite && _folder != "Audio" && _folder != "Particles")
	{
		LOG_WARNING("Content drop: a " + std::string(_kind ? _kind->label : "file") + " makes no actor (" + _file.generic_string() + "); drop it on a property in the Inspector");
		return nullptr;
	}
	Level* _level = _context.GetLevel();
	ClassInfo* _actorClass = ClassRegistry::Find("EmptyActor");
	ClassInfo* _spriteClass = ClassRegistry::Find("SpriteComponent");
	if (!_level || !_actorClass || !_actorClass->factory || !_spriteClass) return nullptr;

	const std::string _name = ContentPath::AssetNameOf(_file);
	_context.history.Record(_context, "Add " + _file.stem().string());
	Actor* _actor = _actorClass->factory(_level);
	_actor->SetName(_file.stem().string());
	_actor->SetPosition(_position);

	if (_sprite)
	{
		SpriteComponent* _component = Cast<SpriteComponent>(_spriteClass->componentFactory(_actor));
		if (_component && _folder == "Textures")
		{
			SetProperty(*_spriteClass, _component, "texture", PropertyValue(_name));
			const UVector2 _size = _component->GetShapeObject()->GetTextureRef().GetSize();
			if (_size.x > 0 && _size.y > 0) _component->SetSize(FVector2(static_cast<float>(_size.x), static_cast<float>(_size.y)));
		}
		else if (_component && _folder == "Shapes")
		{
			SetProperty(*_spriteClass, _component, "shape", PropertyValue(2));	// polygon
			SetProperty(*_spriteClass, _component, "polygon", PropertyValue(_name));
		}
		else if (_component)	// an animation: the size of one frame of its first clip
		{
			const bool _graph = _file.extension() == AnimationGraphAsset::EXTENSION;
			const char* _className = _graph ? "AnimationComponentSM" : "AnimationComponent";
			ClassInfo* _animationClass = ClassRegistry::Find(_className);
			if (Component* _animation = AddComponent(*_actor, _className); _animation && _animationClass)
			{
				SetProperty(*_animationClass, _animation, _graph ? "animationGraph" : "animation", PropertyValue(_name));
				SetProperty(*_animationClass, _animation, "playOnBeginPlay", PropertyValue(true));
			}
			AnimationGraphAsset _graphFile;
			const std::string _clips = _graph ? (AnimationGraphAsset::Load(_name, _graphFile) ? _graphFile.animation : std::string()) : _name;
			if (AnimationAsset _asset; AnimationAsset::Load(_clips, _asset) && !_asset.clips.empty())
				_component->SetSize(_asset.clips.front().frameSize);
		}
	}
	else if (_folder == "Particles")
	{
		if (Component* _particles = AddComponent(*_actor, "ParticleComponent"))
			SetProperty(*ClassRegistry::Find("ParticleComponent"), _particles, "presetFile", PropertyValue(_name));
	}
	else if (Component* _sound = AddComponent(*_actor, "SpatialSoundComponent"))
	{
		SetProperty(*ClassRegistry::Find("SpatialSoundComponent"), _sound, "sound", PropertyValue(_name));
	}

	_context.Select(_actor);
	LOG(VerbosityType::Log, "Content drop: " + _actor->GetName() + " made from " + _file.generic_string());
	return _actor;
}
