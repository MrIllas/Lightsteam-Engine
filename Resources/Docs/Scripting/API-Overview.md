# C# API overview

Every type of the C# API, by subject. Start a script with `using Lightsteam;`, and add `using Lightsteam.UI;` for menus. The **API** tab of the [Code Editor](../Editor/Code-Editor.md#results) lists the same types.

## Objects and components

| Type | Purpose |
| --- | --- |
| [Behaviour](../API/Behaviour.md) | Base class of your scripts, with all callbacks |
| [GameObject](../API/GameObject.md) | Create, find, clone and destroy objects |
| [Component](../API/Component.md) | Base class of everything attached to an object |
| [Transform](../API/Transform.md) | Position, rotation, scale and parents |
| [PrimitiveType](../API/PrimitiveType.md) | Built-in shapes for `CreatePrimitive` |

## Animation

| Type | Purpose |
| --- | --- |
| [Animator](../API/Animator.md) | Play and blend clips, set parameters, control bones and morphs |
| [AnimationEvent](../API/AnimationEvent.md) | Receive a timed marker or range boundary |
| [Director](../API/Director.md) | Play and scrub a sequence |
| [ParticleEmitter](../API/ParticleEmitter.md) | Trigger a burst of particles |

## Sound and music

| Type | Purpose |
| --- | --- |
| [Audio](../API/Audio.md), [AudioClip](../API/Audio.md#audioclip), [AudioPlaylist](../API/Audio.md#audioplaylist) | Play effects and save level preferences |
| [AudioSource](../API/AudioSource.md), [AudioListener](../API/AudioSource.md#audiolistener) | Attach emitters and position the listener |
| [Music](../API/Music.md), [MusicPlayer](../API/Music.md#musicplayer) | Play tracks and playlists across scenes |
| [AudioMixer](../API/AudioMixer.md), [AudioMixerGroup](../API/AudioMixer.md#audiomixergroup), [AudioEffect](../API/AudioMixer.md#audioeffect) | Control groups, processing and snapshots |

## Game UI

These types are in the `Lightsteam.UI` namespace. [Build a game interface](../Editor/Game-UI.md) explains the editor side.

| Type | Purpose |
| --- | --- |
| [Interface](../API/Interface.md#interface) | Create UI objects from a script |
| [UIComponent](../API/Interface.md#uicomponent), [Selectable](../API/Interface.md#selectable), [UIEvent](../API/Interface.md#uievent) | Members and events that UI components share |
| [Canvas](../API/Interface.md#canvas), [CanvasScaler](../API/Interface.md#canvasscaler), [RectTransform](../API/Interface.md#recttransform), [CanvasGroup](../API/Interface.md#canvasgroup), [SafeArea](../API/Interface.md#safearea) | The surface of an interface, and positions on it |
| [Text](../API/Interface.md#text), [Image](../API/Interface.md#image), [Shape](../API/Interface.md#shape), [ProgressBar](../API/Interface.md#progressbar), [Tooltip](../API/Interface.md#tooltip) | What the player sees |
| [Outline](../API/Interface.md#outline), [Shadow](../API/Interface.md#shadow), [Gradient](../API/Interface.md#gradient), [Mask](../API/Interface.md#mask), [RectMask](../API/Interface.md#rectmask) | Effects and clipping |
| [Button](../API/Interface.md#button), [Toggle](../API/Interface.md#toggle), [ToggleGroup](../API/Interface.md#togglegroup), [Slider](../API/Interface.md#slider), [Scrollbar](../API/Interface.md#scrollbar), [Dropdown](../API/Interface.md#dropdown), [InputField](../API/Interface.md#inputfield), [Draggable](../API/Interface.md#draggable), [DropTarget](../API/Interface.md#droptarget) | What the player uses |
| [LayoutGroup](../API/Interface.md#layoutgroup), [GridLayoutGroup](../API/Interface.md#gridlayoutgroup), [LayoutElement](../API/Interface.md#layoutelement), [ContentSizeFitter](../API/Interface.md#contentsizefitter), [AspectRatioFitter](../API/Interface.md#aspectratiofitter), [ScrollView](../API/Interface.md#scrollview), [ListView](../API/Interface.md#listview) | Automatic layout and lists |
| [Billboard](../API/Interface.md#billboard), [DistanceScaler](../API/Interface.md#distancescaler), [WorldAnchor](../API/Interface.md#worldanchor), [UISurface](../API/Interface.md#uisurface) | Interfaces in the 3D world |

## Game, scene and input

| Type | Purpose |
| --- | --- |
| [Application](../API/Application.md) | Version, product name and quitting |
| [Scene](../API/Scene.md) | Load scenes and get the current one |
| [GameTime](../API/GameTime.md) | Unscaled session time for input, menus and cameras |
| [WorldTime](../API/WorldTime.md) | Simulation speed, pause, physics steps and discarded time |
| [Input](../API/Input.md), [Key](../API/Key.md), [MouseButton](../API/MouseButton.md) | Keyboard and mouse |
| [Cursor](../API/Cursor.md), [CursorLockMode](../API/CursorLockMode.md) | Hide or lock the pointer |
| [Screen](../API/Screen.md), [Graphics](../API/Graphics.md) | Resolution, fullscreen and VSync |

## Physics

| Type | Purpose |
| --- | --- |
| [Rigidbody](../API/Rigidbody.md), [ForceMode](../API/ForceMode.md), [RigidbodyConstraints](../API/RigidbodyConstraints.md) | Bodies that physics moves |
| [CharacterController](../API/CharacterController.md) | A capsule for players |
| [Collider](../API/Collider.md), [BoxCollider](../API/BoxCollider.md), [SphereCollider](../API/SphereCollider.md), [CapsuleCollider](../API/CapsuleCollider.md), [MeshCollider](../API/MeshCollider.md) | Shapes |
| [Joint](../API/Joint.md), [FixedJoint](../API/FixedJoint.md), [HingeJoint](../API/HingeJoint.md), [SliderJoint](../API/SliderJoint.md), [DistanceJoint](../API/DistanceJoint.md), [BallJoint](../API/BallJoint.md) | Connections between bodies |
| [Collision](../API/Collision.md), [ContactPoint](../API/ContactPoint.md) | Details of a contact |
| [Physics](../API/Physics.md), [Ray](../API/Ray.md), [RaycastHit](../API/RaycastHit.md), [RaycastTarget](../API/RaycastTarget.md) | Raycasts, shape casts and overlap tests |
| [LayerMask](../API/LayerMask.md), [QueryTriggerInteraction](../API/QueryTriggerInteraction.md) | Filters for queries |

## Rendering

| Type | Purpose |
| --- | --- |
| [Camera](../API/Camera.md) | Projection, layers, viewports, stacking and screen coordinates |
| [CameraProjection](../API/CameraProjection.md), [CameraAspect](../API/CameraAspect.md), [CameraClearFlags](../API/CameraClearFlags.md), [CameraRenderMode](../API/CameraRenderMode.md) | Camera options |
| [RenderTexture](../API/RenderTexture.md), [Skybox](../API/Skybox.md) | Camera feeds and backgrounds |
| [MeshRenderer](../API/MeshRenderer.md) | Mesh and material of an object |
| [Light](../API/Light.md), [LightType](../API/LightType.md), [RenderSettings](../API/RenderSettings.md) | Lamps and ambient light |
| [PostProcessing](../API/PostProcessing.md), [PostEffect](../API/PostProcessing.md#posteffect) | Switch and change the effects of the scene |
| [Material](../API/Material.md), [BlendMode](../API/BlendMode.md), [CullMode](../API/CullMode.md) | Surface values and render state |
| [Shader](../API/Shader.md), [ShaderProperty](../API/ShaderProperty.md), [ShaderPropertyType](../API/ShaderPropertyType.md) | Shaders and global values |
| [Gizmos](../API/Gizmos.md) | Lines, shapes, labels and handles |

## Assets

[Resource](../API/Resource.md) is the base class of [Mesh](../API/Mesh.md), [Texture](../API/Texture.md), [Skybox](../API/Skybox.md), [Material](../API/Material.md), [Shader](../API/Shader.md) and [Prefab](../API/Prefab.md). A [RenderTexture](../API/RenderTexture.md) is a Texture.

## Math

| Type | Purpose |
| --- | --- |
| [Vector2](../API/Vector2.md), [Vector3](../API/Vector3.md), [Vector4](../API/Vector4.md) | Positions, directions and shader values |
| [Vector2Int](../API/Vector2Int.md), [Vector3Int](../API/Vector3Int.md) | Grid cells |
| [Quaternion](../API/Quaternion.md), [Matrix4x4](../API/Matrix4x4.md), [Space](../API/Space.md) | Rotations and transforms |
| [Bounds](../API/Bounds.md), [Rect](../API/Rect.md), [Plane](../API/Plane.md) | Areas and surfaces |
| [Color](../API/Color.md) | Colors, with HSV and hex |
| [AnimationCurve](../API/AnimationCurve.md), [Keyframe](../API/Keyframe.md), [WrapMode](../API/WrapMode.md) | Values that follow an editable curve |
| [Mathf](../API/Mathf.md), [Random](../API/Random.md) | Number helpers, noise and random samples |

## Attributes and debugging

| Type | Purpose |
| --- | --- |
| [SerializeField](../API/SerializeFieldAttribute.md), [HideInInspector](../API/HideInInspectorAttribute.md) | Choose which fields are saved and shown |
| [Header](../API/HeaderAttribute.md), [Tooltip](../API/TooltipAttribute.md), [Range](../API/RangeAttribute.md) | Arrange fields in the Inspector |
| [RequireComponent](../API/RequireComponentAttribute.md), [DisallowMultipleComponent](../API/DisallowMultipleComponentAttribute.md) | Rules for attaching a behaviour |
| [SceneIcon](../API/SceneIconAttribute.md) | Icon in the Scene view |
| [Usage](../API/UsageAttribute.md) | Help text in the API tab |
| [Debug](../API/Debug.md) | Console messages and debug lines |

## Errors

A call that cannot work throws an exception. The Console shows its message and [the behaviour stops](Behaviours.md#time-and-errors), unless your code catches it. A refused value leaves the old one unchanged.

| Exception | Reason |
| --- | --- |
| `InvalidOperationException` | The engine refuses the call. For example, a value is outside its limits, a component is missing, or the call comes from another thread. |
| `ArgumentException` | An argument is unusable, such as NaN or infinity. `ArgumentNullException` and `ArgumentOutOfRangeException` are more exact forms of it. |
| `ObjectDisposedException` | The object or component no longer exists. Check `IsValid` before you use a stored reference. |

A search that finds nothing does not throw. It returns null, false or an empty array.

[C# behaviours](Behaviours.md) · [Your first project](../Getting-started/First-Project.md)
