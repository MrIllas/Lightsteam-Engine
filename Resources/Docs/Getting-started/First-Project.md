# Your first project

Make a small game in which you move a cube with the keyboard, then export it. You need no other tools: the editor includes the C# compiler.

## Create the project

1. Start Lightsteam. In the Project Manager choose **Create**, enter a name and confirm.
2. The editor opens a scene with a Main Camera and a Directional Light. **Scene** is your working view and **Game** shows what the player sees.

## Build the scene

1. In [Hierarchy](../Editor/Hierarchy.md), right-click the root and choose **New > Primitives > Plane**. This is the floor.
2. Add **New > Primitives > Cube** the same way.
3. Select the cube. Press **W** in [Scene](../Editor/Scene.md) and drag the green arrow to lift it above the floor.
4. Look at the Game view. If the cube is out of the picture, select the Main Camera, fly the Scene view to a good spot and press **G**. The camera jumps to your view.

## Write a script

1. In [Library](../Editor/Library.md), right-click an empty space and choose **New > Behaviour...**. Name it `Assets/PlayerMove.cs`.
2. Replace its contents with this code and press **Ctrl+S**.

```csharp
using Lightsteam;

public sealed class PlayerMove : Behaviour
{
    [Tooltip("Metres per second")] public float speed = 4f;

    public override void WorldUpdate()
    {
        var direction = Vector3.Zero;
        if (Input.GetKey(Key.W)) direction += Vector3.Forward;
        if (Input.GetKey(Key.S)) direction -= Vector3.Forward;
        if (Input.GetKey(Key.D)) direction += Vector3.Right;
        if (Input.GetKey(Key.A)) direction -= Vector3.Right;
        transform.Translate(direction.Normalized() * speed * WorldTime.DeltaTime);
    }
}
```

3. Choose **Scripts > Compile Scripts**. Errors appear under **Problems**.
4. Select the cube, choose **Add Component** in [Inspector](../Editor/Inspector.md) and pick **PlayerMove**. The speed is now a field you can edit.

## Play

Press **Play**, click inside the Game view and move with W, A, S and D. Press **Stop** to return to the scene as it was. Changes made during Play are not kept.

## Let physics move it

1. With the cube selected, choose **Add Component > Physics > Rigidbody**. New primitives already have a collider.
2. Lift the cube well above the floor and press Play. It falls and lands on the plane.

A script that writes the Transform every frame works against physics. Use a [Rigidbody](../API/Rigidbody.md) with forces, or a [CharacterController](../API/CharacterController.md) for a player.

## Export the game

1. Save the scene with **File > Save Scene**.
2. Open **File > Build Settings**. `Main.sc` is already in the list of a new project. Set the product name under **Player**.
3. Press **Ctrl+B**. The editor exports the game to `Builds` and starts it.

To share the game, copy the Windows export folder or the macOS app. See [Building a game](../Building/Export.md).

## Next steps

[C# behaviours](../Scripting/Behaviours.md) · [Importing assets](../Assets/Import.md) · [Materials](../Assets/Materials.md) · [Prefabs](../Editor/Prefabs.md)
