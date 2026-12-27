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
sparks.SortingLayer = 1;
sparks.SortingOrder = 5;
sparks.Emit(32);
```

Each billboard emitter sorts as one group by the average position of its active particles. See [transparent ordering](MeshRenderer.md#transparent-ordering). A cloud spanning a glass pane may need separate emitters on each side.
