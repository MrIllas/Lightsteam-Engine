using Lightsteam;

public sealed class NewBehaviour : Behaviour
{
    [Range(0, 20)] public float speed = 5f;

    public override void Update()
    {
        
        Vector3 aux = new Vector3();
        
        if (Input.GetKey(Key.W))
        {
            aux += Vector3.Forward * speed;
        }
        
        if (Input.GetKey(Key.S))
        {
            aux += Vector3.Forward * -speed;
        }
        
        if (Input.GetKey(Key.D))
        {
            aux += Vector3.Right * speed;
        }
        
        if (Input.GetKey(Key.S))
        {
            aux += Vector3.Right * -speed;
        }
        
		     
        
         transform.Translate(aux * Time.DeltaTime);
    }
}
