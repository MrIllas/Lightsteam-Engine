#include "Globals.h"
#include "Light.h"

#include "Shader.h"

Light::Light() : ref(-1), on(false), position(0.0f, 0.0f, 0.0f)
{
	ref = -1;
	on = false;
	position = float3(0.0f, 0.0f, 0.0f);

	lightPosition = float3(0.0f, 5.0f, -5.0f);
	lightColour = float3(1.0f, 1.0f, 1.0f);
	specularStrength = 0.0f;
}

Light::~Light()
{

}

void Light::Init() {}

void Light::SetPos(float x, float y, float z)
{
	position.x = x;
	position.y = y;
	position.z = z;
}

void Light::Render() {}

void Light::Active(bool active) { on = active; }

void Light::SetShaderData(Shader* shader)
{
	shader->SetVec3("lightPos", &lightPosition[0]);
	shader->SetVec3("lightColour", &lightColour[0]);
	shader->SetFloat("specularStrength", specularStrength);
}