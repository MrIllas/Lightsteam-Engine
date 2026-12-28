# ParticleEmitter

Use `gameObject.GetComponent<ParticleEmitter>().Emit()` to release a burst.
Pass a positive count to `Emit(int count)` to override the default amount.
The Inspector controls lifetime in seconds, size, velocity, spread, gravity and color.
[Animation events](AnimationEvent.md) can also trigger a burst.

## Rendering

The default `ParticleRenderMode.Solid` draws a small solid mesh per particle. Choose `AlphaBillboard` for translucent squares or `AdditiveBillboard` for bright sparks. Both billboard modes face each camera and use the particle color's alpha. They test against opaque depth and leave the depth buffer unchanged.

```csharp
var sparks = gameObject.GetComponent<ParticleEmitter>();
sparks.RenderMode = ParticleRenderMode.AdditiveBillboard;
sparks.SoftDistance = 0.12f;
sparks.SortingLayer = 1;
sparks.SortingOrder = 5;
sparks.Emit(32);
```

For Standard 3D billboards, `SoftDistance` controls how far from opaque surfaces the particles start to fade. It accepts 0 to 10 metres. Zero disables fading. Without scene depth, particles retain their normal opacity.

Billboards sort individually alongside transparent meshes. For a cloud spanning a glass pane, give the cloud and glass the same [sorting layer and order](MeshRenderer.md#transparent-ordering). The camera draws particles behind the pane first, then the glass, then the nearer particles.
