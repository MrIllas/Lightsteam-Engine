#include "EmberProcedure.h"
#include "Tools/NlohmannUtilities.h"
#include "EmberMath.h"
#include <algorithm>
#include <format>
#include <set>

namespace Ember
{
	namespace
	{
		using Variables = std::map<std::string, Json>;

		bool ValidName(std::string_view name)
		{
			return !name.empty() && name.size() <= 48 &&
				name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") == name.npos;
		}

		struct Compiler
		{
			Json commands = Json::array();
			std::set<const Json*> implicitRoots;
			size_t work = 0;
			size_t bytes = 0;

			void Charge(size_t size = 0)
			{
				bytes += size;
				if (++work > 100000 || bytes > 2 * 1024 * 1024)
				{
					throw InvalidReply("procedure exceeds its evaluation or memory budget. Split it into smaller groups.");
				}
			}

			Json EvaluateItems(const Json& items, const Variables& scope, int depth)
			{
				Json result = Json::array();
				for (size_t i = 0; i < items.size(); ++i)
				{
					try
					{
						result.push_back(Evaluate(items[i], scope, depth + 1));
					}
					catch (const InvalidReply& issue)
					{
						throw InvalidReply(std::format("[{}] {}", i, issue.what()));
					}
				}
				return result;
			}

			Json Evaluate(const Json& value, const Variables& scope, int depth = 0)
			{
				Charge();
				if (depth > 12)
					throw InvalidReply("procedure expression nesting exceeds 12.");
				if (value.is_string())
				{
					const std::string& text = value.get_ref<const std::string&>();
					if (text.size() > 1024)
						throw InvalidReply("Procedure strings are limited to 1024 bytes.");
					if (!text.starts_with('$'))
					{
						Charge(text.size());
						return text;
					}
					std::map<std::string, nlohmann::json>::const_iterator found = scope.find(text.substr(1));
					if (found == scope.end())
						throw InvalidReply("Unknown procedure variable " + text.substr(0, 64));
					if (found->second.is_string())
						Charge(found->second.get_ref<const std::string&>().size());
					return found->second;
				}
				if (value.is_array())
					return EvaluateItems(value, scope, depth);
				if (!value.is_object())
					return value;
				if (value.size() != 1 || !value.begin()->is_array())
					throw InvalidReply("Expected {operator:[operands]}.");
				const std::string& op = value.begin().key();
				Json args = EvaluateItems(*value.begin(), scope, depth);
				if (op == "concat")
				{
					std::string text;
					for (const nlohmann::json& item : args)
					{
						if (item.is_string())
							text += item.get_ref<const std::string&>();
						else if (item.is_number())
							text += std::format("{}", item.get<double>());
						else
							throw InvalidReply("concat takes strings and numbers.");
						if (text.size() > 1024)
							throw InvalidReply("Procedure name exceeds 1024 bytes.");
					}
					Charge(text.size());
					return text;
				}
				if (op == "==" || op == "!=")
				{
					if (args.size() != 2)
						throw InvalidReply("Expected two operands.");
					if (op == "==")
						return args[0] == args[1];
					return args[0] != args[1];
				}
				try
				{
					return EmberMath::Evaluate(op, args);
				}
				catch (const std::invalid_argument& error)
				{
					throw InvalidReply(error.what());
				}
			}

			std::string Name(const Json& statement, const char* key)
			{
				std::string name = RequireField(statement, key, "string", "procedure").get<std::string>();
				if (!ValidName(name))
				{
					throw InvalidReply("Use a short variable name without a $ prefix.");
				}
				return name;
			}

			void Emit(const Json& statement, Variables& scope)
			{
				std::string action = NodeAction(RequireField(statement, "action", "string", "procedure").get<std::string>());
				if (!ProcedureAction(action))
					throw InvalidReply("Unsupported procedure command. Use the normal editor plan for other operations.");
				if (commands.size() >= 4096)
					throw InvalidReply("A procedure can contain at most 4096 actions.");
				Json args = Json::object();
				for (const NlohmannUtilities::Item<const nlohmann::json>& keyEntry :
					RequireField(statement, "args", "object", "procedure").items())
				{
					const std::string& key = keyEntry.key();
					const nlohmann::json& value = keyEntry.value();
					Charge(key.size());
					try
					{
						args[key] = Evaluate(value, scope);
					}
					catch (const InvalidReply& issue)
					{
						const std::string field = ValidName(key) ? "args." + key : "args";
						throw InvalidReply(action + " " + field + " " + issue.what());
					}
				}
				if (action == "bind_asset" && args["component"] != "mesh" && args["component"] != "material")
				{
					throw InvalidReply("Procedures can only bind meshes or materials.");
				}
				if ((action == "create_node" || action == "place_model" || action == "place_prefab") && !args.contains("folder") && !args.contains("parent") &&
					!implicitRoots.insert(&statement).second)
				{
					throw InvalidReply("Give repeated creations a folder path matching this scene or a functional parent. "
									   "Use folder:[] for intentional scene roots.");
				}
				if (statement.contains("as"))
				{
					if (action != "create_node" && action != "duplicate_node" && action != "place_model" && action != "place_prefab")
					{
						throw InvalidReply("Only node creation returns a procedure reference.");
					}
					scope[Name(statement, "as")] = "$" + std::to_string(commands.size());
				}
				commands.push_back({{"action", action}, {"args", std::move(args)}});
			}

			void Block(const Json& block, Variables& scope, int depth, std::string_view loop = {}, int iteration = 0)
			{
				if (depth > 8)
					throw InvalidReply("Procedure blocks may nest up to eight levels.");
				const nlohmann::json& steps = RequireField(block, "steps", "array", "procedure");
				size_t index = 0;
				try
				{
					for (; index < steps.size(); ++index)
					{
						Statement(steps[index], scope, depth);
					}
				}
				catch (const InvalidReply& issue)
				{
					std::string context;
					if (!loop.empty())
						context = std::format("({}={}) ", loop, iteration);
					throw InvalidReply(std::format("{}steps[{}] {}", context, index, issue.what()));
				}
			}

			void Statement(const Json& statement, Variables& scope, int depth)
			{
				Charge();
				if (statement.contains("for"))
				{
					std::string name = Name(statement, "for");
					nlohmann::json count = Evaluate(statement.at("count"), scope);
					if (!count.is_number())
						throw InvalidReply("Expected a numeric loop count.");
					const double n = count;
					if (!(n >= 0 && n <= 4096) || n != int(n))
						throw InvalidReply("Expected an integer count from 0 to 4096.");
					for (int i = 0; i < n; ++i)
					{
						Charge();
						for (const std::pair<const std::string, nlohmann::json>& keyEntry : scope)
						{
							const nlohmann::json& value = keyEntry.second;
							if (value.is_string())
								Charge(value.get_ref<const std::string&>().size());
						}
						std::map<std::string, nlohmann::json> local = scope;
						local[name] = i;
						Block(statement, local, depth + 1, name, i);
					}
				}
				else if (statement.contains("if"))
				{
					nlohmann::json condition = Evaluate(statement.at("if"), scope);
					if (!condition.is_boolean())
						throw InvalidReply("Expected a boolean condition.");
					if (condition.get<bool>())
					{
						// A conditional may change the values used by later statements in this iteration.
						Block(statement, scope, depth + 1);
					}
				}
				else if (statement.contains("let") || statement.contains("set"))
				{
					const bool assigning = statement.contains("set");
					const std::string name = Name(statement, assigning ? "set" : "let");
					if (assigning && !scope.contains(name))
						throw InvalidReply("Procedure set requires an existing variable. Declare it with let first.");
					nlohmann::json value = Evaluate(statement.at("value"), scope);
					if (!value.is_primitive() && !EmberMath::IsNumericArray(value))
					{
						throw InvalidReply("Variable " + name +
							" requires a scalar or a flat numeric array of 2, 3, 4 or 12 finite numbers. "
							"For other lists use if/set or separate commands.");
					}
					scope[name] = std::move(value);
				}
				else
					Emit(statement, scope);
				if (scope.size() > 64)
					throw InvalidReply("Too many procedure variables.");
			}
		};
	}

	bool ProcedureAction(std::string_view action)
	{
		constexpr std::string_view allowed[] = {"create_node", "duplicate_node", "place_model", "place_prefab", "rename_node", "reparent_node", "organize_node",
			"transform", "set_active", "add_component", "physics", "bind_asset", "camera", "light", "scene_lighting"};
		return std::ranges::contains(allowed, action);
	}

	void CompileProcedure(Step& step, const ToolGroups* selected)
	try
	{
		if (step.args.size() != 1 || !step.args.contains("steps"))
			throw InvalidReply("Expected procedure args containing only steps.");
		Compiler compiler;
		Variables scope;
		compiler.Block(step.args, scope, 0);
		Plan plan;
		Json batch = {{"windows", Json::array()}, {"steps", std::move(compiler.commands)}, {"follow_up", false}};
		AppendPlan(plan, {{"", "engine_plan", std::move(batch)}}, selected);
		step.needs = plan.required;
		step.operations = std::move(plan.steps);
	}
	catch (const Json::exception&)
	{
		throw InvalidReply("Invalid procedure statement. Check count, value and steps.");
	}
}
