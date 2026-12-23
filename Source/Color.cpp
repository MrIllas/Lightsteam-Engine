#include "Color.h"

Color red = Color(1.0f, 0.0f, 0.0f);
Color yellow = Color(1.0f, 1.0f, 0.0f);
Color green = Color(0.0f, 1.0f, 0.0f);
Color blue = Color(0.0f, 0.0f, 1.0f);
Color black = Color(0.0f, 0.0f, 0.0f);
Color white = Color(1.0f, 1.0f, 1.0f);
Color ground = Color(0.56f, 0.72f, 0.42f);

void Color::Set(float r, float g, float b, float a)
{
	this->r = r;
	this->g = g;
	this->b = b;
	this->a = a;
}
