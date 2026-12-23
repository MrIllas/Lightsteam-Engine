#ifndef __COLOR_H__

#define __COLOR_H__

struct Color
{
	float r, g, b, a;

	Color() : r(0.0f), g(0.0f), b(0.0f), a(1.0f)
	{
	}

	Color(float r, float g, float b, float a = 1.0f) : r(r), g(g), b(b), a(a)
	{
	}

	void Set(float r, float g, float b, float a = 1.0f);

	float* operator&()
	{
		return (float*)this;
	}
};

extern Color red;
extern Color green;
extern Color blue;
extern Color black;
extern Color white;
extern Color yellow;
extern Color ground;

#endif // !__COLOR_H__