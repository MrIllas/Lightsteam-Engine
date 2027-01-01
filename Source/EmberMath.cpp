#include "EmberMath.h"
#include "Tools/MathGeoLibUtilities.h"
#include "MathGeoLib/include/Math/MathFunc.h"
#include "MathGeoLib/include/Math/float2.h"
#include "MathGeoLib/include/Math/float3x4.h"
#include "MathGeoLib/include/Math/Quat.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <stdexcept>

namespace EmberMath
{
	using Json = nlohmann::json;

	namespace
	{
		float Number(const Json& value)
		{
			if (!value.is_number() || !math::IsFinite(value.get<float>()))
			{
				throw std::invalid_argument("Expected a finite MathGeoLib number.");
			}
			return value.get<float>();
		}

		float Fraction(const Json& value)
		{
			float t = Number(value);
			if (t < 0 || t > 1)
				throw std::invalid_argument("Interpolation requires t between 0 and 1.");
			return t;
		}

		math::float3 Vector(const Json& value)
		{
			if (!value.is_array() || value.size() != 3)
				throw std::invalid_argument("Expected [x,y,z].");
			return math::float3(Number(value[0]), Number(value[1]), Number(value[2]));
		}

		math::float3 Direction(math::float3 value)
		{
			if (!math::IsFinite(value.LengthSq()) || !value.Normalize())
			{
				throw std::invalid_argument("Expected a nonzero direction with finite length.");
			}
			return value;
		}

		math::Quat Rotation(const Json& value)
		{
			if (!value.is_array() || value.size() != 4)
				throw std::invalid_argument("Expected quaternion [x,y,z,w].");
			math::Quat rotation(Number(value[0]), Number(value[1]), Number(value[2]), Number(value[3]));
			if (!math::IsFinite(rotation.LengthSq()) || !rotation.Normalize())
			{
				throw std::invalid_argument("Expected a nonzero quaternion with finite length.");
			}
			return rotation;
		}

		math::float3x4 Matrix(const Json& value)
		{
			if (!value.is_array() || value.size() != 12)
				throw std::invalid_argument("Expected 12 row-major matrix entries.");
			math::float3x4 matrix;
			for (int i = 0; i < 12; ++i)
			{
				matrix[i / 4][i % 4] = Number(value[i]);
			}
			return matrix;
		}

		Json Pack(const math::float3& value)
		{
			return Json::array({value.x, value.y, value.z});
		}

		Json Pack(const math::Quat& value)
		{
			return Json::array({value.x, value.y, value.z, value.w});
		}

		Json Pack(const math::float3x4& matrix)
		{
			Json entries = Json::array();
			for (int i = 0; i < 12; ++i)
			{
				entries.push_back(matrix[i / 4][i % 4]);
			}
			return entries;
		}

		Json Scalar(std::string_view op, const Json& args)
		{
			if (args.empty())
			{
				if (op == "pi")
					return math::pi;
				if (op == "tau")
					return 2.f * math::pi;
				if (op == "e")
					return math::e;
				return nullptr;
			}
			const float x = Number(args[0]);
			if (args.size() == 1)
			{
				if (op == "sin")
					return math::Sin(x);
				if (op == "cos")
					return math::Cos(x);
				if (op == "tan")
					return math::Tan(x);
				if (op == "sincos")
				{
					const float2 pair = math::SinCos(x);
					return Json::array({pair.x, pair.y});
				}
				if (op == "asin")
					return math::Asin(x);
				if (op == "acos")
					return math::Acos(x);
				if (op == "atan")
					return math::Atan(x);
				if (op == "sinh")
					return math::Sinh(x);
				if (op == "cosh")
					return math::Cosh(x);
				if (op == "tanh")
					return math::Tanh(x);
				if (op == "degtorad")
					return math::DegToRad(x);
				if (op == "radtodeg")
					return math::RadToDeg(x);
				if (op == "sqrt")
					return math::Sqrt(x);
				if (op == "exp")
					return math::Exp(x);
				if (op == "ln")
					return math::Ln(x);
				if (op == "log2")
					return math::Log2(x);
				if (op == "log10")
					return math::Log10(x);
				if (op == "abs")
					return math::Abs(x);
				if (op == "sign")
					return math::Sign(x);
				if (op == "signorzero")
					return math::SignOrZero(x);
				if (op == "floor")
					return math::Floor(x);
				if (op == "ceil")
					return math::Ceil(x);
				if (op == "round")
					return math::Round(x);
				if (op == "frac")
					return math::Frac(x);
				if (op == "clamp01")
					return math::Clamp01(x);
				return nullptr;
			}
			const float y = Number(args[1]);
			if (args.size() == 2)
			{
				if (op == "atan2")
					return math::Atan2(x, y);
				if (op == "pow")
					return math::Pow(x, y);
				if (op == "log")
					return math::Log(x, y);
				if (op == "min")
					return math::Min(x, y);
				if (op == "max")
					return math::Max(x, y);
				if (op == "step")
					return math::Step(x, y);
				if (op == "%" || op == "mod" || op == "modpos")
				{
					if (y == 0)
						throw std::invalid_argument("Cannot divide by zero.");
					if (op == "modpos")
						return math::ModPos(x, y);
					return math::Mod(x, y);
				}
				// Keep the original precision of scalar arithmetic and loop comparisons.
				const double a = args[0], b = args[1];
				if (op == "+")
					return a + b;
				if (op == "-")
					return a - b;
				if (op == "*")
					return a * b;
				if (op == "/")
				{
					if (b == 0)
						throw std::invalid_argument("Cannot divide by zero.");
					return a / b;
				}
				if (op == "<")
					return a < b;
				if (op == "<=")
					return a <= b;
				if (op == ">")
					return a > b;
				if (op == ">=")
					return a >= b;
				return nullptr;
			}
			const float z = Number(args[2]);
			if (op == "lerp")
				return math::Lerp(x, y, z);
			if (op == "invlerp" && math::Abs(y - x) > math::eps)
				return math::InvLerp(x, y, z);
			if (op == "smoothstep" && x < y)
				return math::SmoothStep(x, y, z);
			if (op == "clamp" && y <= z)
				return math::Clamp(x, y, z);
			return nullptr;
		}

		bool SupportedLength(size_t length)
		{
			return length == 2 || length == 3 || length == 4 || length == 12;
		}

		Json At(const Json& args)
		{
			if (args.size() != 2)
			{
				throw std::invalid_argument("At expects exactly two operands, e.g. {\"At\":[[10,20,30],0]}.");
			}
			const nlohmann::json& values = args[0];
			if (!values.is_array() || !SupportedLength(values.size()))
			{
				const std::string received = values.is_array() ? std::format("array of length {}", values.size()) : values.type_name();
				throw std::invalid_argument("At received " + received +
					". Use a flat numeric array of 2, 3, 4 or 12 finite numbers. For other lists use if/set or separate commands.");
			}
			if (!IsNumericArray(values))
			{
				throw std::invalid_argument(
					"At requires a flat numeric array with finite values. For strings or nested arrays use if/set or separate commands.");
			}
			const nlohmann::json& index = args[1];
			if (!index.is_number())
			{
				throw std::invalid_argument(
					std::format("At received a {} index. Use an integer in 0..{}.", index.type_name(), values.size() - 1));
			}
			const double number = index;
			if (!(number >= 0 && number < values.size()) || std::trunc(number) != number)
			{
				throw std::invalid_argument(
					std::format("At index {} is invalid for length {}. Use a zero-based integer in 0..{} or adjust the loop count.", number,
						values.size(), values.size() - 1));
			}
			return values[size_t(number)];
		}

		Json Spatial(std::string_view op, const Json& args)
		{
			const nlohmann::json& first = args[0];
			if (args.size() == 1)
			{
				if (op == "inverse")
				{
					float3x4 matrix = Matrix(first);
					if (!matrix.Inverse())
						throw std::invalid_argument("Cannot invert a singular transform.");
					return Pack(matrix);
				}
				if (op == "quatinverse")
					return Pack(Rotation(first).Conjugated());
				if (op == "toeulerdegrees")
					return Pack(MathGeoLibUtilities::ToEulerDegrees(Rotation(first)));
				float3 v = Vector(first);
				if (op == "fromeulerdegrees")
					return Pack(MathGeoLibUtilities::FromEulerDegrees(v));
				if (op == "degtorad")
					return Pack(math::DegToRad(v));
				if (op == "radtodeg")
					return Pack(math::RadToDeg(v));
				if (op == "length")
					return v.Length();
				if (op == "lengthsq")
					return v.LengthSq();
				if (op == "normalize")
					return Pack(Direction(v));
				return nullptr;
			}
			const nlohmann::json& second = args[1];
			if (args.size() == 3)
			{
				if (op == "fromtrs")
					return Pack(math::float3x4::FromTRS(Vector(first), Rotation(second), Vector(args[2])));
				if (op == "slerp")
					return Pack(Rotation(first).Slerp(Rotation(second), Fraction(args[2])));
				if (op == "lerp")
					return Pack(Vector(first).Lerp(Vector(second), Fraction(args[2])));
				return nullptr;
			}
			if (op == "rotateaxisangle")
				return Pack(math::Quat::RotateAxisAngle(Direction(Vector(first)), Number(second)));
			if (op == "quatmul")
				return Pack(Rotation(first) * Rotation(second));
			if (op == "rotate")
				return Pack(Rotation(first).Transform(Vector(second)));
			if (op == "matmul")
				return Pack(Matrix(first) * Matrix(second));
			if (op == "transformpos")
				return Pack(Matrix(first).TransformPos(Vector(second)));
			if (op == "transformdir")
				return Pack(Matrix(first).TransformDir(Vector(second)));
			if (op == "*" && first.is_number())
				return Pack(Vector(second) * Number(first));
			float3 a = Vector(first);
			if (op == "*" && second.is_number())
				return Pack(a * Number(second));
			if (op == "/" && second.is_number())
			{
				if (Number(second) == 0)
					throw std::invalid_argument("Cannot divide by zero.");
				return Pack(a / Number(second));
			}
			float3 b = Vector(second);
			if (op == "+")
				return Pack(a + b);
			if (op == "-")
				return Pack(a - b);
			if (op == "*")
				return Pack(a.Mul(b));
			if (op == "dot")
				return a.Dot(b);
			if (op == "cross")
				return Pack(a.Cross(b));
			if (op == "distance")
				return a.Distance(b);
			if (op == "distancesq")
				return a.DistanceSq(b);
			if (op == "anglebetween")
				return Direction(a).AngleBetweenNorm(Direction(b));
			if (op == "projectto")
				return Pack(a.ProjectToNorm(Direction(b)));
			if (op == "reflect")
				return Pack(a.Reflect(Direction(b)));
			if (op == "rotatefromto")
			{
				a = Direction(a);
				b = Direction(b);
				// For opposite directions the rotation axis must be perpendicular to the source.
				if (a.Dot(b) < 0 && a.Cross(b).LengthSq() <= 1e-12f)
				{
					return Pack(math::Quat::RotateAxisAngle(a.Perpendicular(), math::pi));
				}
				return Pack(math::Quat::RotateFromTo(a, b));
			}
			return nullptr;
		}
	}

	bool IsNumericArray(const Json& value)
	{
		if (!value.is_array() || !SupportedLength(value.size()))
			return false;
		return std::ranges::all_of(value, [](const Json& item)
		{
			return item.is_number() && math::IsFinite(item.get<float>());
		});
	}

	Json Evaluate(std::string_view operation, const Json& operands)
	{
		if (!operands.is_array() || operation.size() > 32)
		{
			throw std::invalid_argument("Expected a MathGeoLib operation and up to three operands.");
		}
		std::string op(operation);
		for (char& ch : op)
		{
			ch = char(std::tolower(static_cast<unsigned char>(ch)));
		}
		if (op == "at")
			return At(operands);
		if (operands.size() > 3)
			throw std::invalid_argument("Expected up to three MathGeoLib operands.");
		const bool spatial = std::ranges::any_of(operands, [](const Json& item)
		{
			return item.is_array();
		});
		Json result = spatial ? Spatial(op, operands) : Scalar(op, operands);
		if (result.is_null())
			throw std::invalid_argument("Unknown MathGeoLib operation or invalid arguments for " + op + ".");
		if (result.is_array() && !IsNumericArray(result))
			throw std::invalid_argument("Nonfinite MathGeoLib result for " + op + ".");
		if (result.is_number())
			Number(result);
		return result;
	}
}
