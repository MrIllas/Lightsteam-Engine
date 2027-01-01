#include "PostEffects.h"
#include <algorithm>
#include <format>
#include <stdexcept>
#include <utility>

using Json = PostField::Json;
using Color = PostField::Color;
using Palette = PostField::Palette;

static void CheckRange(const PostField& field, const Json& value)
{
	if (!value.is_number() || !(value.get<float>() >= field.low && value.get<float>() <= field.high))
		throw std::runtime_error(std::format("{} must be between {:g} and {:g}", field.key, field.low, field.high));
}

static Color ReadColor(const PostField& field, const Json& value)
{
	if (!value.is_array() || value.size() != 3)
		throw std::runtime_error(std::format("{} needs three color channels", field.key));
	for (const Json& channel : value)
		CheckRange(field, channel);
	return value.get<Color>();
}

Json PostField::Save(const PostSettings& settings) const
{
	if (float PostSettings::* const* number = std::get_if<float PostSettings::*>(&member))
		return settings.*(*number);
	if (int PostSettings::* const* integer = std::get_if<int PostSettings::*>(&member))
		return settings.*(*integer);
	if (bool PostSettings::* const* toggle = std::get_if<bool PostSettings::*>(&member))
		return settings.*(*toggle);
	if (Color PostSettings::* const* color = std::get_if<Color PostSettings::*>(&member))
		return settings.*(*color);
	if (std::string PostSettings::* const* texture = std::get_if<std::string PostSettings::*>(&member))
		return settings.*(*texture);
	return settings.*std::get<Palette PostSettings::*>(member);
}

void PostField::Load(PostSettings& settings, const Json& value) const
{
	if (layerMask)
	{
		const bool valid = value.is_number_unsigned() ? std::in_range<int>(value.get<uint64_t>()) :
			value.is_number_integer() && std::in_range<int>(value.get<int64_t>());
		if (!valid)
			throw std::runtime_error(std::format("{} needs a signed 32-bit layer mask", key));
		settings.*std::get<int PostSettings::*>(member) = value.get<int>();
		return;
	}
	if (bool PostSettings::* const* toggle = std::get_if<bool PostSettings::*>(&member))
	{
		if (!value.is_boolean())
			throw std::runtime_error(std::format("{} must be on or off", key));
		settings.*(*toggle) = value.get<bool>();
		return;
	}
	if (Color PostSettings::* const* color = std::get_if<Color PostSettings::*>(&member))
	{
		settings.*(*color) = ReadColor(*this, value);
		return;
	}
	if (std::string PostSettings::* const* texture = std::get_if<std::string PostSettings::*>(&member))
	{
		if (!value.is_string())
			throw std::runtime_error(std::format("{} needs a texture ID", key));
		settings.*(*texture) = value.get<std::string>();
		return;
	}
	if (Palette PostSettings::* const* palette = std::get_if<Palette PostSettings::*>(&member))
	{
		if (!value.is_array() || value.size() > PostEffects::maximumColors)
			throw std::runtime_error(std::format("{} needs up to {} RGB colors", key, PostEffects::maximumColors));
		Palette colors;
		for (const Json& entry : value)
			colors.push_back(ReadColor(*this, entry));
		settings.*(*palette) = std::move(colors);
		return;
	}
	CheckRange(*this, value);
	const float number = value.get<float>();
	if (least > 0 && number != 0 && number < least)
		throw std::runtime_error(std::format("{} must be off (0) or between {:g} and {:g}", key, least, high));
	if (int PostSettings::* const* integer = std::get_if<int PostSettings::*>(&member))
	{
		if (!value.is_number_integer())
			throw std::runtime_error(std::format("{} needs a whole number", key));
		settings.*(*integer) = value.get<int>();
	}
	else
		settings.*std::get<float PostSettings::*>(member) = number;
}

void PostField::Copy(const PostSettings& source, PostSettings& target) const
{
	if (float PostSettings::* const* number = std::get_if<float PostSettings::*>(&member))
		target.*(*number) = source.*(*number);
	else if (int PostSettings::* const* integer = std::get_if<int PostSettings::*>(&member))
		target.*(*integer) = source.*(*integer);
	else if (bool PostSettings::* const* toggle = std::get_if<bool PostSettings::*>(&member))
		target.*(*toggle) = source.*(*toggle);
	else if (Color PostSettings::* const* color = std::get_if<Color PostSettings::*>(&member))
		target.*(*color) = source.*(*color);
	else if (std::string PostSettings::* const* texture = std::get_if<std::string PostSettings::*>(&member))
		target.*(*texture) = source.*(*texture);
	else
	{
		Palette PostSettings::* const palette = std::get<Palette PostSettings::*>(member);
		target.*palette = source.*palette;
	}
}

bool PostEffect::Polyx() const
{
	return fields.empty() || std::ranges::any_of(fields, &PostField::polyx);
}

static const std::vector<PostEffect>& List()
{
	using Post = PostSettings;
	static const std::vector<PostEffect> effects = {
		{"Exposure", "Exposure", "Light", "Brightens or darkens the whole picture, by hand or automatically.",
			{{.key = "stops",
				 .member = &Post::exposure,
				 .low = -16,
				 .high = 16,
				 .step = .05f,
				 .tooltip = "Each stop doubles or halves the light. With Automatic it corrects the measured result."},
				{.key = "automatic",
					.member = &Post::autoExposure,
					.tooltip = "Measure the picture and adapt to bright and dark places, like an eye."},
				{.key = "adaptationRate",
					.member = &Post::adaptationRate,
					.low = .1f,
					.high = 20,
					.tooltip = "How fast Automatic follows a change of light."},
				{.key = "localExposure",
					.member = &Post::localExposure,
					.tooltip = "Lifts shadows and tames highlights separately in each part of the picture.",
					.polyx = false}},
			[](const Post& post)
	{
		return post.exposure != 0 || post.autoExposure || post.localExposure > 0;
	},
			[](Post& post)
	{
		post.exposure = .5f;
	}},
		{"ToneMapping", "Tone Mapping", "Light", "Fits bright light into what a screen can show, instead of clipping it to white.", {},
			[](const Post& post)
	{
		return post.toneMap;
	},
			[](Post& post)
	{
		post.toneMap = true;
	}},
		{"Bloom", "Bloom", "Light", "Adds a glow around bright areas.",
			{{.key = "intensity", .member = &Post::bloom, .high = 5},
				{.key = "threshold",
					.member = &Post::bloomThreshold,
					.high = 100,
					.step = .02f,
					.tooltip = "Only light brighter than this glows."}},
			[](const Post& post)
	{
		return post.bloom > 0;
	},
			[](Post& post)
	{
		post.bloom = .5f;
	}},
		{"WhiteBalance", "White Balance", "Color", "Makes the picture warmer or cooler.",
			{{.key = "temperature", .member = &Post::temperature, .low = -1, .tooltip = "Negative is cooler, positive is warmer."},
				{.key = "tint", .member = &Post::tint, .low = -1, .tooltip = "Negative is greener, positive is more magenta."}},
			[](const Post& post)
	{
		return post.temperature != 0 || post.tint != 0;
	},
			[](Post& post)
	{
		post.temperature = .15f;
	}},
		{"ColorAdjustments", "Color Adjustments", "Color", "Changes how strong the colors and the contrast are.",
			{{.key = "saturation", .member = &Post::saturation, .high = 2, .tooltip = "Zero is black and white, one keeps the colors."},
				{.key = "contrast", .member = &Post::contrast, .high = 2, .tooltip = "One keeps the contrast."}},
			[](const Post& post)
	{
		return post.saturation != 1 || post.contrast != 1;
	},
			[](Post& post)
	{
		post.saturation = post.contrast = 1.15f;
	}},
		{"LiftGammaGain", "Lift Gamma Gain", "Color", "Tints dark, middle and bright tones separately.",
			{{.key = "lift", .member = &Post::lift, .low = -1, .step = .005f, .tooltip = "Added to dark tones.", .polyx = false},
				{.key = "gamma",
					.member = &Post::gamma,
					.low = .1f,
					.high = 4,
					.step = .005f,
					.tooltip = "Brightens middle tones above one.",
					.polyx = false},
				{.key = "gain", .member = &Post::gain, .high = 4, .step = .005f, .tooltip = "Multiplies bright tones.", .polyx = false}},
			[](const Post& post)
	{
		return post.lift != Color{} || post.gamma != Color{1, 1, 1} || post.gain != Color{1, 1, 1};
	},
			[](Post& post)
	{
		post.gain = {1.15f, 1.15f, 1.15f};
	}},
		{"ColorLookup", "Color Lookup", "Color", "Recolors the picture with a lookup texture.",
			{{.key = "texture",
				 .member = &Post::gradingLut,
				 .tooltip = "Horizontal N squared by N linear RGB strip, N = 2 to 128. Red varies fastest, blue selects the tile.",
				 .polyx = false},
				{.key = "intensity", .member = &Post::lutStrength, .polyx = false}},
			[](const Post& post)
	{
		return !post.gradingLut.empty() && post.lutStrength > 0;
	},
			[](Post&)
	{
	}},
		{"DepthOfField", "Depth of Field", "Lens", "Blurs what is nearer or farther than the focus distance.",
			{{.key = "intensity", .member = &Post::depthOfField, .polyx = false},
				{.key = "focusDistance",
					.member = &Post::focusDistance,
					.low = .01f,
					.high = 1e6f,
					.step = .05f,
					.unit = " m",
					.polyx = false}},
			[](const Post& post)
	{
		return post.depthOfField > 0;
	},
			[](Post& post)
	{
		post.depthOfField = .5f;
	}},
		{"MotionBlur", "Motion Blur", "Lens", "Blurs moving objects and camera movement.",
			{{.key = "intensity", .member = &Post::motionBlur, .polyx = false}},
			[](const Post& post)
	{
		return post.motionBlur > 0;
	},
			[](Post& post)
	{
		post.motionBlur = .5f;
	}},
		{"LensDistortion", "Lens Distortion", "Lens", "Bends the picture inwards or outwards.",
			{{.key = "intensity", .member = &Post::lensDistortion, .low = -1, .polyx = false}},
			[](const Post& post)
	{
		return post.lensDistortion != 0;
	},
			[](Post& post)
	{
		post.lensDistortion = .3f;
	}},
		{"ChromaticAberration", "Chromatic Aberration", "Lens", "Splits the colors towards the corners.",
			{{.key = "intensity", .member = &Post::chromaticAberration, .polyx = false}},
			[](const Post& post)
	{
		return post.chromaticAberration > 0;
	},
			[](Post& post)
	{
		post.chromaticAberration = .4f;
	}},
		{"FilmGrain", "Film Grain", "Lens", "Adds moving noise like photographic film.",
			{{.key = "intensity", .member = &Post::grain, .polyx = false}},
			[](const Post& post)
	{
		return post.grain > 0;
	},
			[](Post& post)
	{
		post.grain = .35f;
	}},
		{"Vignette", "Vignette", "Lens", "Darkens the corners.", {{.key = "intensity", .member = &Post::vignette}},
			[](const Post& post)
	{
		return post.vignette > 0;
	},
			[](Post& post)
	{
		post.vignette = .35f;
	}},
		{"Outline", "Outline", "Style", "Draws lines around objects.",
			{{.key = "layerMask",
				 .member = &Post::outlineMask,
				 .tooltip = "Draw outlines only on objects in these layers. Meshes with Ink set to Off stay excluded.",
				 .layerMask = true},
				{.key = "opacity", .member = &Post::outline},
				{.key = "crease",
					.member = &Post::crease,
					.high = 180,
					.least = 1,
					.step = 1,
					.unit = "\xC2\xB0",
					.tooltip = "Draw edges where adjacent normals differ by at least this angle. Zero disables crease lines."},
				{.key = "width",
					.member = &Post::outlineWidth,
					.low = 1,
					.high = 4,
					.step = 1,
					.unit = " px",
					.tooltip = "Line width on the camera grid before enlargement."},
				{.key = "color",
					.member = &Post::inkColor,
					.tooltip = "Used by meshes set to Camera ink. A palette in Color Reduction also maps this color.",
					.swatch = true}},
			[](const Post& post)
	{
		return post.outline > 0 && post.outlineMask != 0;
	},
			[](Post& post)
	{
		post.outline = .8f;
	}},
		{"ColorReduction", "Color Reduction", "Style", "Limits the number of colors for a retro look.",
			{{.key = "levels",
				 .member = &Post::colorLevels,
				 .high = 256,
				 .least = 2,
				 .step = 1,
				 .tooltip = "Zero keeps full color. Choose 2 to 256 levels per channel."},
				{.key = "palette", .member = &Post::palette, .tooltip = "Optionally map to up to 16 sRGB colors. Overrides Levels."},
				{.key = "dither",
					.member = &Post::dither,
					.tooltip = "Ordered dithering for Levels or Palette. Zero keeps the closest color."}},
			[](const Post& post)
	{
		return post.colorLevels >= 2 || !post.palette.empty();
	}, [](Post& post)
	{
		post.colorLevels = 8;
		post.dither = .5f;
	}}};
	return effects;
}

std::span<const PostEffect> PostEffects::All()
{
	return List();
}

const PostEffect* PostEffects::Find(std::string_view name)
{
	for (const PostEffect& effect : All())
		if (name == effect.name)
			return &effect;
	return nullptr;
}

void PostEffects::KeepPolyx(PostSettings& settings)
{
	const PostSettings neutral;
	for (const PostEffect& effect : All())
	{
		for (const PostField& field : effect.fields)
			if (!field.polyx)
				field.Copy(neutral, settings);
	}
}

bool PostSettings::Enabled() const
{
	return std::ranges::any_of(PostEffects::All(), [this](const PostEffect& effect)
	{
		return effect.active(*this);
	});
}
