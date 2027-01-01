#include "Tools/MiniaudioUtilities.h"
#include <algorithm>
#include <cmath>

using namespace Audio;

namespace
{
	int Kind(const Json& effect)
	{
		static const std::string names[] = {"Low Pass", "High Pass", "Echo", "Reverb", "Distortion", "Compressor"};
		for (int i = 0; i < 6; ++i)
			if (effect.at("type") == names[i])
				return i;
		throw std::runtime_error("Unknown audio effect");
	}

	void Mix(ma_node* node, const float** in, ma_uint32*, float** out, ma_uint32* count)
	{
		Audio::Rack& rack = *static_cast<Rack*>(node);
		float* samples = out[0];
		if (in && in[0])
			std::copy_n(in[0], *count * 2, samples);
		else
			std::fill_n(samples, *count * 2, 0.f);
		if (rack.mono)
		{
			for (unsigned i = 0; i < 2 * *count; i += 2)
				samples[i] = samples[i + 1] = (samples[i] + samples[i + 1]) * .5f;
		}
		for (std::unique_ptr<Audio::Processor>& effect : rack.effects)
			effect->Process(samples, *count);
		float level = rack.gain.load();
		float pan = rack.pan.load();
		float l = level * std::sqrt(1.f - std::max(0.f, pan));
		float r = level * std::sqrt(1.f + std::min(0.f, pan));
		float a = 0, b = 0;
		for (unsigned i = 0; i < 2 * *count; i += 2)
		{
			a = std::max(a, std::abs(samples[i] *= l));
			b = std::max(b, std::abs(samples[i + 1] *= r));
		}
		rack.left.store(std::max(a, rack.left.load() * .94f));
		rack.right.store(std::max(b, rack.right.load() * .94f));
	}
}

void Processor::Set(const Json& effect, int rate)
{
	mix = effect.value("bypass", false) ? 0.f : std::clamp(effect.value("mix", 1.f), 0.f, 1.f);
	coefficient = 1.f - std::exp(-6.283185f * std::clamp(effect.value("frequency", 1000.f), 10.f, 22000.f) / rate);
	feedback = std::clamp(effect.value("feedback", .4f), 0.f, .96f);
	delay = 2 * int(rate * std::clamp(effect.value("delay", .25f), .005f, 1.f));
	drive = std::clamp(effect.value("drive", 2.f), 1.f, 50.f);
	threshold = std::clamp(effect.value("threshold", .5f), .001f, 1.f);
	ratio = std::clamp(effect.value("ratio", 4.f), 1.f, 32.f);
}

void Processor::Process(float* output, size_t frames)
{
	const float wet = mix.load();
	if (wet == 0)
		return;
	const float alpha = coefficient.load(), decay = feedback.load(), strength = drive.load();
	const float limit = threshold.load(), compression = ratio.load();
	const int offset = delay.load();
	for (size_t i = 0; i < frames * 2; ++i)
	{
		float x = output[i], y = x;
		float& previous = state[i % 2];
		switch (type)
		{
			case 0:
			case 1:
				previous += alpha * (x - previous);
				y = type == 0 ? previous : x - previous;
				break;
			case 2:
			case 3:
			{
				const size_t size = history.size();
				y = history[(head + size - offset) % size];
				if (type == 3)
				{
					float reflections = y;
					for (int tap : {7, 11, 17, 23})
						reflections += history[(head + size - 2 * (tap * offset / 64)) % size];
					previous += .38f * (reflections * .2f - previous);
					y = previous;
				}
				history[head] = x + decay * y;
				head = (head + 1) % size;
				break;
			}
			case 4:
				y = std::tanh(x * strength);
				break;
			case 5:
			{
				previous += (std::abs(x) > previous ? .08f : .001f) * (std::abs(x) - previous);
				if (previous > limit)
					y *= (limit + (previous - limit) / compression) / previous;
				break;
			}
		}
		output[i] = x + wet * (y - x);
	}
}

Rack::~Rack()
{
	if (initialized)
		ma_node_uninit(&base, nullptr);
}

bool Rack::Open(ma_engine& engine, const Json& stack, bool forceMono)
{
	mono = forceMono;
	unsigned int rate = ma_engine_get_sample_rate(&engine);
	for (const nlohmann::ordered_json& spec : stack)
	{
		std::unique_ptr<Audio::Processor> processor = std::make_unique<Processor>();
		processor->type = Kind(spec);
		if (processor->type == 2 || processor->type == 3)
			processor->history.resize(2 * rate);
		processor->Set(spec, rate);
		effects.emplace_back(std::move(processor));
	}
	description = stack;
	static const ma_node_vtable functions{Mix, nullptr, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING};
	ma_node_config config = ma_node_config_init();
	const ma_uint32 stereo = 2;
	config.vtable = &functions;
	config.pInputChannels = &stereo;
	config.pOutputChannels = &stereo;
	initialized = ma_node_init(ma_engine_get_node_graph(&engine), &config, nullptr, &base) == MA_SUCCESS;
	return initialized;
}

bool Rack::Update(const Json& stack, int rate)
{
	if (description == stack)
		return true;
	if (stack.size() != effects.size())
		return false;
	for (size_t i = 0; i < stack.size(); ++i)
		if (effects[i]->type != Kind(stack[i]))
			return false;
	for (size_t i = 0; i < stack.size(); ++i)
		effects[i]->Set(stack[i], rate);
	description = stack;
	return true;
}

void Rack::Connect(ma_node* parent)
{
	if (ma_node_attach_output_bus(&base, 0, parent, 0) != MA_SUCCESS)
		throw std::runtime_error("Cannot route audio");
}
