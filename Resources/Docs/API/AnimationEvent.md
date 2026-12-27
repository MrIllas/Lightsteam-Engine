# AnimationEvent

Override `public override void OnAnimationEvent(AnimationEvent marker)` in a
[Behaviour](Behaviour.md) on the same node. The marker contains Name, Clip, Time
in seconds, Phase and Data. Phase is `time` on entry and `end` on exit. Time reports the
boundary crossed, including the end time of a range. A Director delivers its
own events to behaviours on the Director's node and uses `Timeline` for Clip. See [Animation](../Editor/Animation.md#events).
