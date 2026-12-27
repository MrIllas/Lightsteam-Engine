# ParticleEmitter

Use `gameObject.GetComponent<ParticleEmitter>().Emit()` to release a burst.
Pass a positive count to `Emit(int count)` to override the default amount.
The Inspector controls lifetime in seconds, size, velocity, spread, gravity and color.
[Animation events](AnimationEvent.md) can also trigger a burst.
