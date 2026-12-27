#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "UI/lab/BenchParts.h"
#include "UI/lab/BenchGeometry.h"
#include "UI/ComponentView.h"
#include "UI/SfmlVec.h"

namespace {
	using CircuitLab::ComponentType;
	using CircuitLab::ComponentValue;
	using CircuitLab::Lab::PartState;

	const sf::Color METAL(190, 195, 200);
	const sf::Color METAL_DARK(110, 115, 122);
	const sf::Color RED(214, 55, 45);
	const sf::Color BLACK(28, 28, 30);
	const sf::Color CARD(226, 224, 214);
	const sf::Color CARD_INK(35, 35, 40);

	double Value(const PartState &part, ComponentValue key, double fallback = 0.0)
	{
		const auto it = part.values.find(key);
		return it != part.values.end() ? it->second : fallback;
	}

	// "330 Ω", "4.7 kΩ", "100 nF"
	std::string Quantity(double value, const char *unit)
	{
		struct Prefix { double scale; const char *name; };
		static const Prefix prefixes[] = { { 1e9, "G" }, { 1e6, "M" }, { 1e3, "k" }, { 1.0, "" },
			{ 1e-3, "m" }, { 1e-6, "\xC2\xB5" }, { 1e-9, "n" }, { 1e-12, "p" } };
		Prefix chosen{ 1.0, "" };
		for (const Prefix &p : prefixes)
		{
			chosen = p;
			if (std::abs(value) >= p.scale)
				break;
		}
		if (value == 0.0)
			chosen = { 1.0, "" };

		char buffer[48];
		std::snprintf(buffer, sizeof(buffer), "%.3g %s%s", value / chosen.scale, chosen.name, unit);
		return buffer;
	}

	const char *const OHM = "\xCE\xA9";

	// Sui condensatori si legge "1000 \xC2\xB5F", non "1 mF"
	std::string FaradText(double farad)
	{
		if (farad < 1e-3 || farad >= 0.1)
			return Quantity(farad, "F");
		char buffer[48];
		std::snprintf(buffer, sizeof(buffer), "%.0f \xC2\xB5" "F", farad * 1e6);
		return buffer;
	}

	void Circle(sf::RenderTarget &target, const sf::RenderStates &states, sf::Vector2f center, float radius,
		sf::Color fill, sf::Color outline = sf::Color::Transparent, float thickness = 0.0f)
	{
		sf::CircleShape circle(radius, 36);
		circle.setOrigin({ radius, radius });
		circle.setPosition(center);
		circle.setFillColor(fill);
		circle.setOutlineColor(outline);
		circle.setOutlineThickness(thickness);
		target.draw(circle, states);
	}

	void Segment(sf::RenderTarget &target, const sf::RenderStates &states, CircuitLab::Vec2 a, CircuitLab::Vec2 b,
		float width, sf::Color color)
	{
		CircuitLab::Lab::DrawThickLine(target, { a, b }, width, color, states);
	}

	// I morsetti: boccole metalliche con un anello del colore della polarità
	void DrawPosts(sf::RenderTarget &target, const PartState &part, const sf::RenderStates &states)
	{
		const auto &posts = CircuitLab::Lab::ShapeOf(part.type).posts;
		for (size_t i = 0; i < posts.size(); i++)
		{
			const std::string label = posts[i].label;
			const sf::Color ring = (label == "+" || label == "V/mA") ? RED : (label == "-" || label == "COM") ? BLACK : METAL_DARK;
			const sf::Vector2f at = CircuitLab::ToSf(posts[i].offset);
			Circle(target, states, at, CircuitLab::Lab::POST_RADIUS, ring);
			Circle(target, states, at, CircuitLab::Lab::POST_RADIUS - 3.0f, METAL);
			Circle(target, states, at, 2.0f, METAL_DARK);
		}
	}

	void DrawBattery(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states)
	{
		for (const float x : { -22.0f, 22.0f })
			CircuitLab::Lab::DrawRoundedBox(target, { x, -44.0f }, { 14.0f, 22.0f }, 3.0f, METAL, states);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 14.0f }, { 78.0f, 100.0f }, 8.0f, sf::Color(32, 62, 130), states);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, -26.0f }, { 78.0f, 20.0f }, 8.0f, sf::Color(214, 160, 40), states);
		CircuitLab::Lab::DrawLabel(target, font, "+", { -22.0f, -26.0f }, 18, BLACK, states);
		CircuitLab::Lab::DrawLabel(target, font, "\xE2\x88\x92", { 22.0f, -26.0f }, 18, BLACK, states);
		CircuitLab::Lab::DrawLabel(target, font, Quantity(Value(part, ComponentValue::voltage), "V"), { 0.0f, 18.0f }, 22, sf::Color::White, states);
		CircuitLab::Lab::DrawLabel(target, font, "BATTERIA", { 0.0f, 44.0f }, 11, sf::Color(180, 200, 240), states);
	}

	void DrawResistor(sf::RenderTarget &target, const PartState &part, const sf::RenderStates &states)
	{
		static const sf::Color DIGITS[] = { sf::Color(20, 20, 20), sf::Color(121, 72, 35), sf::Color(206, 40, 32),
			sf::Color(240, 128, 24), sf::Color(238, 212, 24), sf::Color(42, 150, 62), sf::Color(36, 90, 200),
			sf::Color(140, 70, 190), sf::Color(130, 130, 130), sf::Color(245, 245, 245) };
		const sf::Color gold(200, 164, 60), silver(196, 200, 206);

		Segment(target, states, { -60.0f, 0.0f }, { 60.0f, 0.0f }, 4.0f, METAL);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 0.0f }, { 74.0f, 28.0f }, 11.0f, sf::Color(214, 184, 140), states,
			sf::Color(120, 96, 66), 1.0f);

		const auto bands = CircuitLab::Lab::ResistorBands(Value(part, ComponentValue::resistance));
		const sf::Color multiplier = bands[2] == -2 ? silver : bands[2] == -1 ? gold : DIGITS[std::clamp(bands[2], 0, 9)];
		const std::pair<float, sf::Color> stripes[] = { { -23.0f, DIGITS[bands[0]] }, { -11.0f, DIGITS[bands[1]] },
			{ 1.0f, multiplier }, { 22.0f, gold } };
		for (const auto &[x, color] : stripes)
			CircuitLab::Lab::DrawRoundedBox(target, { x, 0.0f }, { 7.0f, 28.0f }, 0.5f, color, states);
	}

	// Corpo nero con la fascetta chiara dalla parte del catodo: la corrente va verso la fascetta
	void DrawDiode(sf::RenderTarget &target, const sf::Font &font, const sf::RenderStates &states)
	{
		Segment(target, states, { -60.0f, 0.0f }, { 60.0f, 0.0f }, 4.0f, METAL);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 0.0f }, { 66.0f, 28.0f }, 7.0f, sf::Color(34, 34, 38), states,
			sf::Color(92, 92, 98), 1.0f);
		CircuitLab::Lab::DrawRoundedBox(target, { 20.0f, 0.0f }, { 9.0f, 28.0f }, 0.5f, sf::Color(205, 208, 214), states);
		CircuitLab::Lab::DrawLabel(target, font, "1N4007", { -8.0f, 0.0f }, 10, sf::Color(175, 175, 182), states);
	}

	// Ceramico: un dischetto con il suo codice, si può girare come si vuole
	void DrawCapacitor(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states)
	{
		Segment(target, states, { -10.0f, 4.0f }, { -18.0f, 34.0f }, 4.0f, METAL);
		Segment(target, states, { 10.0f, 4.0f }, { 18.0f, 34.0f }, 4.0f, METAL);
		Circle(target, states, { 0.0f, -12.0f }, 27.0f, sf::Color(218, 132, 44), sf::Color(150, 82, 22), 2.0f);
		Circle(target, states, { -10.0f, -23.0f }, 6.0f, sf::Color(255, 255, 255, 80)); // riflesso
		CircuitLab::Lab::DrawLabel(target, font, CircuitLab::Lab::CapacitorCode(Value(part, ComponentValue::capacitance, 100e-9)),
			{ 0.0f, -10.0f }, 15, sf::Color(62, 30, 8), states);
	}

	// Elettrolitico: un cilindro con la striscia dei "-" dalla parte del polo negativo
	void DrawElectrolytic(sf::RenderTarget &target, const sf::Font &font, const sf::RenderStates &states,
		const CircuitLab::Lab::PartLife &life)
	{
		Segment(target, states, { -9.0f, 12.0f }, { -18.0f, 42.0f }, 4.0f, METAL);
		Segment(target, states, { 9.0f, 12.0f }, { 18.0f, 42.0f }, 4.0f, METAL);
		// Montato al contrario si gonfia, come fa quello vero prima di rompersi
		if (life.reversed)
			CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, -54.0f }, { 34.0f, 14.0f }, 7.0f, METAL, states, METAL_DARK, 1.0f);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, -18.0f }, { 52.0f, 66.0f }, 8.0f, sf::Color(34, 58, 118), states,
			sf::Color(18, 30, 70), 1.0f);
		CircuitLab::Lab::DrawRoundedBox(target, { 15.0f, -18.0f }, { 15.0f, 66.0f }, 4.0f, sf::Color(202, 210, 224), states);
		for (const float y : { -38.0f, -18.0f, 2.0f })
			CircuitLab::Lab::DrawLabel(target, font, "\xE2\x88\x92", { 15.0f, y }, 16, sf::Color(34, 58, 118), states);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, -49.0f }, { 48.0f, 9.0f }, 4.0f, METAL, states);
		CircuitLab::Lab::DrawLabel(target, font, "+", { -12.0f, -18.0f }, 20, sf::Color::White, states);
	}

	// Filo di rame avvolto su un nucleo di ferrite
	void DrawInductor(sf::RenderTarget &target, const sf::RenderStates &states)
	{
		Segment(target, states, { -60.0f, 0.0f }, { 60.0f, 0.0f }, 4.0f, METAL);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 0.0f }, { 76.0f, 18.0f }, 4.0f, sf::Color(72, 74, 82), states);
		for (float x = -28.0f; x <= 28.0f; x += 8.0f)
		{
			Segment(target, states, { x - 2.0f, -14.0f }, { x + 3.0f, 14.0f }, 6.0f, sf::Color(150, 76, 34));
			Segment(target, states, { x - 2.0f, -13.0f }, { x + 2.0f, 9.0f }, 3.0f, sf::Color(222, 134, 68));
		}
	}

	// Lo schermo del generatore: la forma del segnale, quanto è alto e quante volte al secondo
	void DrawGeneratorScreen(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states)
	{
		const sf::Color ink(140, 255, 170);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, -18.0f }, { 112.0f, 46.0f }, 4.0f, sf::Color(20, 40, 30), states);

		const bool dc = part.waveForm == CircuitLab::WaveFormType::dcWaveForm;
		std::vector<CircuitLab::Vec2> wave;
		if (dc)
			wave = { { -50.0f, -24.0f }, { -6.0f, -24.0f } };
		else if (part.waveForm == CircuitLab::WaveFormType::squareWaveForm)
			wave = { { -50.0f, -30.0f }, { -39.0f, -30.0f }, { -39.0f, -6.0f }, { -28.0f, -6.0f }, { -28.0f, -30.0f },
				{ -17.0f, -30.0f }, { -17.0f, -6.0f }, { -6.0f, -6.0f } };
		else
			for (int i = 0; i <= 32; i++)
				wave.push_back({ -50.0f + 44.0f * i / 32.0f, -18.0f - 12.0f * std::sin(4.0f * std::numbers::pi_v<float> * i / 32.0f) });
		CircuitLab::Lab::DrawThickLine(target, wave, 2.0f, ink, states);

		const double volts = Value(part, dc ? ComponentValue::voltage : ComponentValue::amplitude);
		CircuitLab::Lab::DrawLabel(target, font, Quantity(volts, "V"), { 26.0f, -27.0f }, 14, ink, states);
		CircuitLab::Lab::DrawLabel(target, font, dc ? std::string("continua") : Quantity(Value(part, ComponentValue::frequency), "Hz"),
			{ 26.0f, -9.0f }, 12, ink, states);
	}

	void DrawGenerator(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states)
	{
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 0.0f }, { 126.0f, 126.0f }, 10.0f, sf::Color(190, 200, 212), states,
			METAL_DARK, 2.0f);
		CircuitLab::Lab::DrawLabel(target, font, "GENERATORE", { 0.0f, -51.0f }, 11, sf::Color(40, 48, 64), states);
		DrawGeneratorScreen(target, font, part, states);
		for (const float x : { -28.0f, 28.0f })
		{
			Circle(target, states, { x, 20.0f }, 11.0f, sf::Color(48, 52, 60), METAL_DARK, 2.0f);
			Segment(target, states, { x, 20.0f }, { x + (x < 0 ? -6.0f : 6.0f), 13.0f }, 2.5f, sf::Color::White);
		}
	}

	// Alone di luce: opaco al centro e trasparente al bordo, sommato a quello che c'è sotto
	void Glow(sf::RenderTarget &target, sf::RenderStates states, sf::Vector2f center, float radius, sf::Color color, float strength)
	{
		constexpr int SIDES = 48;
		sf::VertexArray fan(sf::PrimitiveType::TriangleFan, SIDES + 2);
		color.a = static_cast<std::uint8_t>(std::clamp(strength, 0.0f, 1.0f) * 255.0f);
		fan[0] = sf::Vertex{ center, color };
		color.a = 0;
		for (int i = 0; i <= SIDES; i++)
		{
			const float angle = 6.2831853f * static_cast<float>(i) / SIDES;
			fan[i + 1] = sf::Vertex{ center + sf::Vector2f(std::cos(angle), std::sin(angle)) * radius, color };
		}
		states.blendMode = sf::BlendAdd;
		target.draw(fan, states);
	}

	// Il colore tra quello spento e quello acceso
	sf::Color Mix(sf::Color off, sf::Color on, float t)
	{
		auto channel = [t](std::uint8_t a, std::uint8_t b)
		{
			return static_cast<std::uint8_t>(a + (b - a) * std::clamp(t, 0.0f, 1.0f));
		};
		return sf::Color(channel(off.r, on.r), channel(off.g, on.g), channel(off.b, on.b), channel(off.a, on.a));
	}

	// La luminosità vista dall'occhio cresce in fretta alle basse intensità: con la radice anche
	// pochi mA si notano, restando più corrente = più luce
	float Perceived(float brightness)
	{
		return std::sqrt(std::clamp(brightness, 0.0f, 1.0f));
	}

	void DrawLed(sf::RenderTarget &target, const PartState &part, const sf::RenderStates &states, const CircuitLab::Lab::PartLife &life)
	{
		static const sf::Color COLORS[] = { sf::Color(150, 40, 34), sf::Color(152, 124, 10), sf::Color(30, 110, 55), sf::Color(36, 74, 150) };
		static const sf::Color LIT[] = { sf::Color(255, 90, 70), sf::Color(255, 224, 40), sf::Color(80, 255, 120), sf::Color(80, 160, 255) };
		const int variant = std::clamp(part.variant, 0, 3);
		const float light = Perceived(life.brightness);
		const sf::Color color = Mix(COLORS[variant], LIT[variant], light);

		Segment(target, states, { -9.0f, 0.0f }, { -18.0f, 40.0f }, 4.0f, METAL);
		Segment(target, states, { 9.0f, 0.0f }, { 18.0f, 40.0f }, 4.0f, METAL);
		Circle(target, states, { 0.0f, -22.0f }, 24.0f, color);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, -10.0f }, { 48.0f, 24.0f }, 2.0f, color, states);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 4.0f }, { 56.0f, 8.0f }, 3.0f, color, states);
		Circle(target, states, { -9.0f, -30.0f }, 6.0f, sf::Color(255, 255, 255, 90)); // riflesso
		if (light > 0.0f)
		{
			Glow(target, states, { 0.0f, -18.0f }, 40.0f + 40.0f * light, LIT[variant], 0.75f * light);
			Glow(target, states, { 0.0f, -20.0f }, 18.0f, sf::Color::White, 0.6f * light);
		}
	}

	void DrawLamp(sf::RenderTarget &target, const PartState &, const sf::RenderStates &states, const CircuitLab::Lab::PartLife &life)
	{
		const float light = Perceived(life.brightness);
		Segment(target, states, { -10.0f, 20.0f }, { -28.0f, 40.0f }, 4.0f, METAL);
		Segment(target, states, { 10.0f, 20.0f }, { 28.0f, 40.0f }, 4.0f, METAL);
		Circle(target, states, { 0.0f, -22.0f }, 30.0f, Mix(sf::Color(225, 235, 240, 120), sf::Color(255, 236, 150, 235), light), METAL, 2.0f);
		CircuitLab::Lab::DrawThickLine(target, { { -8.0f, 8.0f }, { -9.0f, -20.0f }, { -5.0f, -28.0f }, { 0.0f, -20.0f },
			{ 5.0f, -28.0f }, { 9.0f, -20.0f }, { 8.0f, 8.0f } }, 2.0f, Mix(sf::Color(90, 84, 76), sf::Color(255, 140, 20), light), states);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 16.0f }, { 34.0f, 22.0f }, 3.0f, METAL, states, METAL_DARK, 1.0f);
		for (const float y : { 11.0f, 17.0f, 23.0f })
			Segment(target, states, { -17.0f, y }, { 17.0f, y - 3.0f }, 1.5f, METAL_DARK);
		if (light > 0.0f)
		{
			Glow(target, states, { 0.0f, -22.0f }, 46.0f + 56.0f * light, sf::Color(255, 210, 90), 0.8f * light);
			Glow(target, states, { 0.0f, -20.0f }, 18.0f, sf::Color::White, 0.7f * light);
		}
	}

	void DrawSwitch(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states)
	{
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 14.0f }, { 110.0f, 32.0f }, 7.0f, sf::Color(70, 66, 62), states);
		Segment(target, states, { -44.0f, 14.0f }, { -22.0f, 4.0f }, 5.0f, METAL);
		Segment(target, states, { 44.0f, 14.0f }, { 22.0f, 4.0f }, 5.0f, METAL);
		Circle(target, states, { 22.0f, 4.0f }, 5.0f, METAL);

		const CircuitLab::Vec2 tip = part.switchClosed ? CircuitLab::Vec2(22.0f, 0.0f) : CircuitLab::Vec2(10.0f, -28.0f);
		Segment(target, states, { -22.0f, 2.0f }, tip, 7.0f, sf::Color(214, 160, 90));
		Circle(target, states, { -22.0f, 3.0f }, 6.0f, METAL, METAL_DARK, 1.0f);
		Circle(target, states, CircuitLab::ToSf(tip), 7.0f, RED);
		CircuitLab::Lab::DrawLabel(target, font, part.switchClosed ? "CHIUSO" : "APERTO", { 0.0f, 21.0f }, 10, sf::Color::White, states);
	}

	// Lo schermo del multimetro: spento mostra i trattini, con troppa corrente diventa rosso
	void DrawScreen(sf::RenderTarget &target, const sf::Font &font, const sf::RenderStates &states, const CircuitLab::Lab::PartLife &life)
	{
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, -44.0f }, { 94.0f, 34.0f }, 3.0f,
			life.overload ? sf::Color(240, 150, 120) : sf::Color(176, 200, 164), states);
		CircuitLab::Lab::DrawLabel(target, font, life.display.empty() ? "- - - -" : life.display, { 0.0f, -44.0f }, 18,
			sf::Color(20, 32, 20), states);
	}

	void DrawMultimeter(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states,
		const CircuitLab::Lab::PartLife &life)
	{
		const bool ammeter = part.variant != 0;
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 0.0f }, { 122.0f, 154.0f }, 14.0f, sf::Color(228, 176, 30), states);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 3.0f }, { 108.0f, 136.0f }, 9.0f, sf::Color(58, 60, 66), states);
		DrawScreen(target, font, states, life);

		// Selettore: a sinistra la tensione, a destra la corrente
		Circle(target, states, { 0.0f, 8.0f }, 19.0f, sf::Color(32, 32, 36), METAL_DARK, 2.0f);
		Segment(target, states, { 0.0f, 8.0f }, ammeter ? CircuitLab::Vec2(15.0f, 0.0f) : CircuitLab::Vec2(-15.0f, 0.0f), 5.0f, sf::Color::White);
		CircuitLab::Lab::DrawLabel(target, font, "V", { -34.0f, -4.0f }, 16, ammeter ? METAL_DARK : sf::Color::White, states);
		CircuitLab::Lab::DrawLabel(target, font, "mA", { 36.0f, -4.0f }, 14, ammeter ? sf::Color::White : METAL_DARK, states);
		CircuitLab::Lab::DrawLabel(target, font, "V/mA", { -30.0f, 42.0f }, 10, sf::Color::White, states);
		CircuitLab::Lab::DrawLabel(target, font, "COM", { 30.0f, 42.0f }, 10, sf::Color::White, states);
	}

	void DrawGroundBlock(sf::RenderTarget &target, const sf::Font &font, const sf::RenderStates &states)
	{
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 0.0f }, { 54.0f, 62.0f }, 7.0f, sf::Color(60, 130, 70), states);
		Segment(target, states, { 0.0f, -12.0f }, { 0.0f, 2.0f }, 3.0f, sf::Color::White);
		Segment(target, states, { -14.0f, 3.0f }, { 14.0f, 3.0f }, 3.0f, sf::Color::White);
		Segment(target, states, { -9.0f, 9.0f }, { 9.0f, 9.0f }, 3.0f, sf::Color::White);
		Segment(target, states, { -4.0f, 15.0f }, { 4.0f, 15.0f }, 3.0f, sf::Color::White);
		CircuitLab::Lab::DrawLabel(target, font, "massa", { 0.0f, 24.0f }, 10, sf::Color::White, states);
	}

	// Il valore da scrivere sotto a un cartoncino generico
	std::string ValueText(const PartState &part)
	{
		switch (part.type)
		{
		case ComponentType::capacitor:
		case ComponentType::electrolytic: return FaradText(Value(part, ComponentValue::capacitance));
		case ComponentType::inductor:   return Quantity(Value(part, ComponentValue::inductance), "H");
		default:                        return "";
		}
	}

	// Per i componenti senza un disegno proprio: un cartoncino con il simbolo dello schema
	void DrawCard(sf::RenderTarget &target, const PartState &part, const sf::RenderStates &states)
	{
		const auto &shape = CircuitLab::Lab::ShapeOf(part.type);
		CircuitLab::Lab::DrawRoundedBox(target, { 0.0f, 0.0f }, CircuitLab::ToSf(shape.size), 9.0f, CARD, states, METAL_DARK, 1.0f);

		const sf::Vector2f center = states.transform.transformPoint({ 0.0f, 0.0f });
		const CircuitLab::ComponentView symbol(part.id, CircuitLab::FromSf(center), 0.0f, "", part.type);
		symbol.DrawSymbol(target, CARD_INK, part.waveForm, part.switchClosed, part.variant);

		// Dal terminale del simbolo al morsetto
		const auto &offsets = symbol.GetComponentDesign().terminalOffset;
		for (size_t i = 0; i < shape.posts.size() && i < offsets.size(); i++)
			Segment(target, states, { static_cast<float>(offsets[i].x), static_cast<float>(offsets[i].y) }, shape.posts[i].offset, 1.5f, CARD_INK);
	}
}

void CircuitLab::Lab::DrawRoundedBox(sf::RenderTarget &target, sf::Vector2f center, sf::Vector2f size, float radius,
	sf::Color fill, const sf::RenderStates &states, sf::Color outline, float outlineThickness)
{
	constexpr int CORNER_POINTS = 6;
	radius = std::min({ radius, size.x / 2.0f, size.y / 2.0f });
	const sf::Vector2f half = size / 2.0f;
	// Centri degli archi ai quattro angoli, in senso orario da quello in basso a destra
	const sf::Vector2f corners[] = { { half.x - radius, half.y - radius }, { -half.x + radius, half.y - radius },
		{ -half.x + radius, -half.y + radius }, { half.x - radius, -half.y + radius } };

	sf::ConvexShape shape(4 * CORNER_POINTS);
	for (int c = 0; c < 4; c++)
		for (int i = 0; i < CORNER_POINTS; i++)
		{
			const float angle = (c + static_cast<float>(i) / (CORNER_POINTS - 1)) * std::numbers::pi_v<float> / 2.0f;
			shape.setPoint(c * CORNER_POINTS + i, corners[c] + sf::Vector2f(std::cos(angle), std::sin(angle)) * radius);
		}
	shape.setPosition(center);
	shape.setFillColor(fill);
	shape.setOutlineColor(outline);
	shape.setOutlineThickness(outlineThickness);
	target.draw(shape, states);
}

// Ogni tratto è un rettangolo (due triangoli), con un tondo sui punti di giunzione
void CircuitLab::Lab::DrawThickLine(sf::RenderTarget &target, const std::vector<Vec2> &points, float width,
	sf::Color color, const sf::RenderStates &states)
{
	thread_local std::vector<sf::Vertex> vertices;
	vertices.clear();
	const float half = width / 2.0f;
	for (size_t i = 1; i < points.size(); i++)
	{
		const Vec2 a = points[i - 1], b = points[i];
		const Vec2 d = b - a;
		const float length = d.Length();
		if (length < 1e-4f)
			continue;
		const Vec2 n = Vec2(-d.y, d.x) * (half / length);
		for (const Vec2 &p : { a + n, b + n, b - n, a + n, b - n, a - n })
			vertices.push_back(sf::Vertex{ ToSf(p), color });
	}
	target.draw(vertices.data(), vertices.size(), sf::PrimitiveType::Triangles, states);

	if (width >= 3.0f)
		for (const Vec2 &p : points)
			Circle(target, states, ToSf(p), half, color);
}

void CircuitLab::Lab::DrawLabel(sf::RenderTarget &target, const sf::Font &font, const std::string &text,
	sf::Vector2f center, unsigned int size, sf::Color color, const sf::RenderStates &states)
{
	sf::Text label(font, sf::String::fromUtf8(text.begin(), text.end()), size);
	label.setFillColor(color);
	const sf::FloatRect bounds = label.getLocalBounds();
	label.setOrigin({ std::round(bounds.position.x + bounds.size.x / 2.0f), std::round(bounds.position.y + bounds.size.y / 2.0f) });
	label.setPosition(center);
	target.draw(label, states);
}

sf::Color CircuitLab::Lab::CableColor(const Cable &cable, ComponentType typeA, ComponentType typeB)
{
	auto polarity = [](ComponentType type, int terminal)
	{
		const std::string label = ShapeOf(type).posts.at(terminal).label;
		return (label == "+" || label == "V/mA") ? 1 : (label == "-" || label == "COM") ? -1 : 0;
	};
	const int a = polarity(typeA, cable.a.second);
	const int b = polarity(typeB, cable.b.second);
	if (a + b > 0)
		return RED;
	if (a + b < 0)
		return BLACK;

	static const sf::Color PALETTE[] = { sf::Color(240, 196, 24), sf::Color(48, 120, 220), sf::Color(238, 126, 30),
		sf::Color(236, 236, 236), sf::Color(160, 90, 200), sf::Color(60, 190, 190) };
	// Simmetrico rispetto ai due capi
	const int key = (cable.a.first + cable.b.first) * 7 + (cable.a.second + cable.b.second) * 3 +
		cable.a.first * cable.b.first;
	return PALETTE[static_cast<size_t>(key) % std::size(PALETTE)];
}

std::string CircuitLab::Lab::PartName(ComponentType type)
{
	if (type == ComponentType::resistor)
		return "Resistenza";
	const ComponentTypeInfo *info = FindComponentType(type);
	if (!info)
		return "Componente";
	const std::string label = info->paletteLabel; // "Nome (tasto)"
	return label.substr(0, label.find(" ("));
}

void CircuitLab::Lab::DrawPart(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states,
	const PartLife &life)
{
	switch (part.type)
	{
	case ComponentType::battery:         DrawBattery(target, font, part, states); break;
	case ComponentType::resistor:        DrawResistor(target, part, states); break;
	case ComponentType::led:             DrawLed(target, part, states, life); break;
	case ComponentType::lamp:            DrawLamp(target, part, states, life); break;
	case ComponentType::switchComponent: DrawSwitch(target, font, part, states); break;
	case ComponentType::multimeter:      DrawMultimeter(target, font, part, states, life); break;
	case ComponentType::diode:           DrawDiode(target, font, states); break;
	case ComponentType::capacitor:       DrawCapacitor(target, font, part, states); break;
	case ComponentType::electrolytic:    DrawElectrolytic(target, font, states, life); break;
	case ComponentType::inductor:        DrawInductor(target, states); break;
	case ComponentType::voltageGenerator: DrawGenerator(target, font, part, states); break;
	case ComponentType::ground:          DrawGroundBlock(target, font, states); break;
	default:                             DrawCard(target, part, states); break;
	}
	DrawPosts(target, part, states);
}

// Sotto al pezzo: la sigla (la stessa dello schema) e il valore che non si legge sul disegno
void CircuitLab::Lab::DrawPartLabel(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states,
	const PartLife &life)
{
	// La lettura deve restare leggibile anche con un cavetto che passa sopra lo strumento
	if (part.type == ComponentType::multimeter)
		DrawScreen(target, font, states, life);
	if (part.type == ComponentType::voltageGenerator)
		DrawGeneratorScreen(target, font, part, states);

	std::string text = std::string(ComponentPrefix(part.type)) + std::to_string(part.id);
	switch (part.type)
	{
	case ComponentType::resistor: text += "  " + Quantity(Value(part, ComponentValue::resistance), OHM); break;
	case ComponentType::lamp:
		text += "  " + Quantity(Value(part, ComponentValue::nominalVoltage), "V") + " " + Quantity(Value(part, ComponentValue::nominalPower), "W");
		break;
	default:
		if (const std::string value = ValueText(part); !value.empty())
			text += "  " + value;
		break;
	}
	const float below = ShapeOf(part.type).size.y / 2.0f + 11.0f;
	DrawLabel(target, font, text, { 0.0f, below }, 13, sf::Color(235, 240, 235), states);
}
