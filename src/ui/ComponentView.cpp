#include "UI/ComponentView.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <span>
#include <vector>

// Definizione della mappa statica dei design grafici per ogni tipo di componente.
// Gli offset dei terminali sono relativi al centro del componente.
// Esempio per il resistore: terminale 0 in alto (0, -20), terminale 1 in basso (0, +20).
const std::map<CircuitLab::ComponentType, CircuitLab::ComponentDesign> CircuitLab::ComponentView::s_design = {
	// { tipo, { larghezza, altezza, raggioTerminale, { offsetTerm0, offsetTerm1, ... } } }
	{ CircuitLab::ComponentType::resistor,      { 20, 40, 4, { {0, -20}, {0, 20} }, -1 } },
	{ CircuitLab::ComponentType::voltageGenerator,  { 20, 40, 4, { {0, -20}, {0, 20} }, 0 } },
	{ CircuitLab::ComponentType::ground,         { 20, 20, 4, { {0, -20} }, -1 } },
	{ CircuitLab::ComponentType::capacitor,      { 20, 40, 4, { {0, -20}, {0, 20} }, -1 } },
	// Il terminale 0 è il +
	{ CircuitLab::ComponentType::electrolytic,   { 24, 40, 4, { {0, -20}, {0, 20} }, 0 } },
	{ CircuitLab::ComponentType::inductor,       { 20, 40, 4, { {0, -20}, {0, 20} }, -1 } },
	{ CircuitLab::ComponentType::switchComponent, { 20, 40, 4, { {0, -20}, {0, 20} }, -1 } },
	{ CircuitLab::ComponentType::diode,          { 20, 40, 4, { {0, -20}, {0, 20} }, -1 } },
	// 4 terminali: 0/1 = primario +/-, 2/3 = secondario +/- (vedi Transformer.h)
	{ CircuitLab::ComponentType::transformer,    { 44, 44, 4, { {-20, -20}, {-20, 20}, {20, -20}, {20, 20} }, -1 } },
	// 3 terminali: 0 = comune (in basso), 1/2 = via 1/via 2 (in alto a sx/dx)
	{ CircuitLab::ComponentType::changeoverSwitch, { 30, 40, 4, { {0, 20}, {-15, -20}, {15, -20} }, -1 } },
	// 3 terminali: 0 = base (a sinistra), 1 = collettore (in alto a destra),
	// 2 = emettitore (in basso a destra) — vedi Transistor.h
	{ CircuitLab::ComponentType::transistor,     { 40, 44, 4, { {-20, 0}, {18, -20}, {18, 20} }, -1 } },
	// Come l'NPN: stessa geometria e terminali, cambia solo il verso della freccia (vedi DrawSymbol)
	{ CircuitLab::ComponentType::transistorPnp,  { 40, 44, 4, { {-20, 0}, {18, -20}, {18, 20} }, -1 } },
	// Come il transistor bipolare: 0 = gate (a sinistra), 1 = drain (in alto a destra),
	// 2 = source (in basso a destra) — vedi Mosfet.h
	{ CircuitLab::ComponentType::mosfetN,        { 40, 44, 4, { {-20, 0}, {18, -20}, {18, 20} }, -1 } },
	{ CircuitLab::ComponentType::mosfetP,        { 40, 44, 4, { {-20, 0}, {18, -20}, {18, 20} }, -1 } },
	// Il terminale 0 è il polo positivo (pila) o il puntale rosso (multimetro)
	{ CircuitLab::ComponentType::battery,        { 22, 40, 4, { {0, -20}, {0, 20} }, 0 } },
	{ CircuitLab::ComponentType::led,            { 36, 40, 4, { {0, -20}, {0, 20} }, -1 } },
	{ CircuitLab::ComponentType::lamp,           { 24, 40, 4, { {0, -20}, {0, 20} }, -1 } },
	{ CircuitLab::ComponentType::multimeter,     { 28, 40, 4, { {0, -20}, {0, 20} }, 0 } },
};

CircuitLab::ComponentView::ComponentView(int componentLink, const Vec2 &position,
	float rotation, const std::string &name, ComponentType type, bool mirrored) :
	m_position(position),
	m_rotation(rotation),
	m_mirrored(mirrored),
	m_name(name),
	m_componentLink(componentLink),
	m_type(type)
{}

void CircuitLab::ComponentView::Save(nlohmann::json & j) const
{
	j["componentLink"] = GetComponentLink();
	j["name"] = GetName();
	j["type"] = GetComponentType();
	j["position"] = { GetPosition().x, GetPosition().y };
	j["rotation"] = GetRotation();
	j["mirrored"] = IsMirrored();
	if (m_benchPosition)
		j["benchPosition"] = { m_benchPosition->x, m_benchPosition->y };
}

namespace {
	// Disegna un componente come un insieme di segmenti in coordinate LOCALI
	// (origine = centro del componente, come gli offset dei terminali in
	// ComponentDesign), trasformati con la stessa posizione/rotazione del
	// componente. "type" è LineStrip per un percorso continuo (es. lo zigzag)
	// o Lines per segmenti indipendenti a coppie di punti (es. i due lead).
	void DrawLocalSegments(sf::RenderTarget &target, const sf::RenderStates &states,
		std::span<const sf::Vector2f> points, sf::PrimitiveType type, sf::Color color)
	{
		// Un buffer riusato per tutti i segmenti: ne vengono disegnati decine per fotogramma
		thread_local std::vector<sf::Vertex> vertices;
		vertices.clear();
		for (const auto &p : points)
			vertices.push_back(sf::Vertex{ p, color });
		target.draw(vertices.data(), vertices.size(), type, states);
	}

	// Bobina verticale da yStart a yEnd: gobbe successive tutte dalla stessa parte
	// (verso destra se sign > 0), approssimate campionando una curva, attorno a x = baseX.
	void DrawCoil(sf::RenderTarget &target, const sf::RenderStates &states,
		float baseX, float sign, float yStart, float yEnd, float amplitude, sf::Color color)
	{
		constexpr int HUMPS = 3;
		constexpr int SAMPLES_PER_HUMP = 8;

		std::vector<sf::Vector2f> points;
		points.reserve(HUMPS * SAMPLES_PER_HUMP + 1);
		for (int i = 0; i <= HUMPS * SAMPLES_PER_HUMP; i++)
		{
			float t = static_cast<float>(i) / (HUMPS * SAMPLES_PER_HUMP); // 0..1 lungo tutta la bobina
			float humpPhase = std::fmod(t * HUMPS, 1.0f);
			points.push_back({
				baseX + sign * amplitude * std::sin(humpPhase * std::numbers::pi_v<float>),
				yStart + t * (yEnd - yStart)
				});
		}
		DrawLocalSegments(target, states, points, sf::PrimitiveType::LineStrip, color);
	}
}

// target è sf::RenderTarget (non sf::RenderWindow) apposta: sia il canvas
// (sf::RenderWindow) sia l'anteprima della palette (sf::RenderTexture, vedi
// UI::BuildPaletteIcons) derivano da RenderTarget e possono disegnare lo
// stesso simbolo senza duplicare questa funzione.
void CircuitLab::ComponentView::DrawSymbol(sf::RenderTarget &target, sf::Color color, WaveFormType waveForm, bool switchClosed, int variant) const
{
	// Trasforma le coordinate locali (definite come gli offset dei terminali:
	// origine al centro, terminali a y=-20/+20) nella posizione e rotazione
	// correnti del componente sul canvas.
	sf::Transform transform;
	transform.translate({ GetPosition().x, GetPosition().y });
	transform.rotate(sf::degrees(GetRotation()));
	// Lo specchio sta DOPO la rotazione nella composizione: i punti locali vengono prima
	// specchiati e poi ruotati, come per le posizioni dei terminali.
	if (IsMirrored())
		transform.scale({ -1.0f, 1.0f });
	sf::RenderStates states;
	states.transform = transform;

	auto draw = [&](std::initializer_list<sf::Vector2f> points, sf::PrimitiveType type)
	{
		DrawLocalSegments(target, states, std::span<const sf::Vector2f>(points.begin(), points.size()), type, color);
	};

	// Il cerchio di generatore, lampadina e strumento (sta al centro: non serve la trasformazione)
	auto drawCircle = [&](float radius)
	{
		sf::CircleShape circle(radius);
		circle.setOrigin({ radius, radius });
		circle.setPosition({ GetPosition().x, GetPosition().y });
		circle.setFillColor(sf::Color::Transparent);
		circle.setOutlineColor(color);
		circle.setOutlineThickness(1.0f);
		target.draw(circle);
	};

	switch (GetComponentType())
	{
	case ComponentType::resistor:
		// Simbolo IEC: rettangolo vuoto tra i due lead.
		draw({ {0,-20}, {0,-12} }, sf::PrimitiveType::Lines);
		draw({ {-8,-12}, {8,-12}, {8,12}, {-8,12}, {-8,-12} }, sf::PrimitiveType::LineStrip);
		draw({ {0,12}, {0,20} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::capacitor:
		// Due piastre parallele con un lead perpendicolare su ciascuna.
		draw({ {0,-20}, {0,-4} }, sf::PrimitiveType::Lines);
		draw({ {-10,-4}, {10,-4} }, sf::PrimitiveType::Lines);
		draw({ {-10,4}, {10,4} }, sf::PrimitiveType::Lines);
		draw({ {0,4}, {0,20} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::electrolytic:
		// La piastra positiva è un rettangolo vuoto, la negativa è piena; accanto al + il suo segno
		draw({ {0,-20}, {0,-7} }, sf::PrimitiveType::Lines);
		draw({ {-10,-7}, {10,-7}, {10,-2}, {-10,-2}, {-10,-7} }, sf::PrimitiveType::LineStrip);
		for (const float y : { 3.0f, 4.0f, 5.0f })
			draw({ {-10,y}, {10,y} }, sf::PrimitiveType::Lines);
		draw({ {0,5}, {0,20} }, sf::PrimitiveType::Lines);
		draw({ {5,-14}, {13,-14} }, sf::PrimitiveType::Lines);
		draw({ {9,-18}, {9,-10} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::ground:
		// Lead seguito da tre barre orizzontali decrescenti.
		draw({ {0,-20}, {0,-10} }, sf::PrimitiveType::Lines);
		draw({ {-10,-10}, {10,-10} }, sf::PrimitiveType::Lines);
		draw({ {-6,-5}, {6,-5} }, sf::PrimitiveType::Lines);
		draw({ {-2,0}, {2,0} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::inductor:
	{
		// Lead-bobina-lead: gobbe successive tutte dalla stessa parte,
		// approssimate campionando una curva (stesso approccio della sinusoide
		// disegnata dentro il generatore di tensione, vedi sotto).
		draw({ {0,-20}, {0,-10} }, sf::PrimitiveType::Lines);
		draw({ {0,10}, {0,20} }, sf::PrimitiveType::Lines);

		DrawCoil(target, states, 0.0f, 1.0f, -10.0f, 10.0f, 8.0f, color);
		break;
	}

	case ComponentType::voltageGenerator:
	{
		// Due lead verso un cerchio; dentro il cerchio, +/- per una sorgente DC
		// oppure un'icona della forma d'onda (sinusoide/quadra) per le altre.
		draw({ {0,-20}, {0,-14} }, sf::PrimitiveType::Lines);
		draw({ {0,14}, {0,20} }, sf::PrimitiveType::Lines);

		drawCircle(14.0f);

		if (waveForm == WaveFormType::sineWaveForm)
		{
			// Una sinusoide completa disegnata come linea spezzata.
			constexpr int SINE_SEGMENTS = 8;
			std::vector<sf::Vector2f> points;
			points.reserve(SINE_SEGMENTS + 1);
			for (int i = 0; i <= SINE_SEGMENTS; i++)
			{
				float t = static_cast<float>(i) / SINE_SEGMENTS;
				points.push_back({
					(t - 0.5f) * 16.0f,
					-std::sin(t * 2.0f * std::numbers::pi_v<float>) * 5.0f
					});
			}
			DrawLocalSegments(target, states, points, sf::PrimitiveType::LineStrip, color);
		}
		else if (waveForm == WaveFormType::squareWaveForm)
		{
			draw({ {-8,4}, {-8,-4}, {0,-4}, {0,4}, {8,4}, {8,-4} }, sf::PrimitiveType::LineStrip);
		}
		else // DC (o none): simbolo "+" in alto, "-" in basso
		{
			draw({ {-4,-8}, {4,-8} }, sf::PrimitiveType::Lines);
			draw({ {0,-11}, {0,-5} }, sf::PrimitiveType::Lines);
			draw({ {-4,8}, {4,8} }, sf::PrimitiveType::Lines);
		}
		break;
	}

	case ComponentType::switchComponent:
		// Due lead verso i punti di contatto; la "lama" è un segmento dritto tra
		// i due contatti se chiuso, oppure inclinato lontano dal contatto
		// inferiore se aperto.
		draw({ {0,-20}, {0,-12} }, sf::PrimitiveType::Lines);
		draw({ {0,12}, {0,20} }, sf::PrimitiveType::Lines);
		draw({ {0,-12}, switchClosed ? sf::Vector2f{0,12} : sf::Vector2f{9,6} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::diode:
		// Anodo (terminale 0, in alto) -> triangolo con l'apice verso il catodo
		// (terminale 1, in basso), chiuso da una barra sul lato del catodo.
		draw({ {0,-20}, {0,-8} }, sf::PrimitiveType::Lines);
		draw({ {-8,-8}, {8,-8}, {0,8}, {-8,-8} }, sf::PrimitiveType::LineStrip);
		draw({ {-8,8}, {8,8} }, sf::PrimitiveType::Lines);
		draw({ {0,8}, {0,20} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::transformer:
	{
		// Nucleo: due barre verticali tra i due avvolgimenti.
		draw({ {-3,-15}, {-3,15} }, sf::PrimitiveType::Lines);
		draw({ {3,-15}, {3,15} }, sf::PrimitiveType::Lines);

		// Lead di ciascun terminale verso il proprio avvolgimento.
		draw({ {-20,-20}, {-20,-15} }, sf::PrimitiveType::Lines);
		draw({ {-20,15}, {-20,20} }, sf::PrimitiveType::Lines);
		draw({ {20,-20}, {20,-15} }, sf::PrimitiveType::Lines);
		draw({ {20,15}, {20,20} }, sf::PrimitiveType::Lines);

		// Ciascun avvolgimento: stessa approssimazione a gobbe dell'induttore
		// (vedi sopra) ma verticale, rivolta verso il nucleo al centro.
		DrawCoil(target, states, -20.0f, 1.0f, -15.0f, 15.0f, 6.0f, color);  // primario: gobbe verso il nucleo (a destra)
		DrawCoil(target, states, 20.0f, -1.0f, -15.0f, 15.0f, 6.0f, color);  // secondario: gobbe verso il nucleo (a sinistra)

		// Pallini di polarità (convenzione standard): indicano quale coppia di
		// terminali ha la stessa fase istantanea, sul lato dei terminali "+" (0 e 2).
		auto drawDot = [&](float x, float y)
		{
			sf::CircleShape dot(2.0f);
			dot.setOrigin({ 2.0f, 2.0f });
			dot.setPosition({ x, y });
			dot.setFillColor(color);
			target.draw(dot, states);
		};
		drawDot(-14.0f, -13.0f);
		drawDot(14.0f, -13.0f);
		break;
	}

	case ComponentType::changeoverSwitch:
		// Comune (terminale 0, in basso) verso il perno al centro; le due vie
		// (terminali 1/2, in alto a sx/dx) verso i rispettivi contatti. La "lama"
		// va sempre dal perno a UN contatto (mai aperta come lo Switch: il
		// deviatore è sempre chiuso su una delle due vie). switchClosed==true
		// indica la via 2 attiva (vedi ChangeoverSwitch::IsSwitchClosed).
		draw({ {0,20}, {0,12} }, sf::PrimitiveType::Lines);
		draw({ {-15,-20}, {-15,-12} }, sf::PrimitiveType::Lines);
		draw({ {15,-20}, {15,-12} }, sf::PrimitiveType::Lines);
		draw({ {0,12}, switchClosed ? sf::Vector2f{15,-12} : sf::Vector2f{-15,-12} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::transistor:
	case ComponentType::transistorPnp:
		// Simbolo IEC/ANSI di un BJT: lead di base orizzontale (terminale 0)
		// verso una barra verticale, da cui partono in diagonale i lead di
		// collettore (terminale 1, in alto) ed emettitore (terminale 2, in
		// basso). La freccia piena sul lead dell'emettitore, vicino al
		// terminale, è la convenzione che distingue NPN (rivolta verso
		// l'esterno: corrente convenzionale uscente dall'emettitore) da PNP
		// (rivolta verso la barra di base: corrente entrante) — i vertici sono
		// calcolati lungo la direzione esatta del lead (non a occhio), per
		// restare allineata qualunque cosa cambi nelle coordinate qui sopra.
		draw({ {-20,0}, {-6,0} }, sf::PrimitiveType::Lines);
		draw({ {-6,-14}, {-6,14} }, sf::PrimitiveType::Lines);
		draw({ {-6,-8}, {18,-20} }, sf::PrimitiveType::Lines);
		draw({ {-6,8}, {18,20} }, sf::PrimitiveType::Lines);
		if (GetComponentType() == ComponentType::transistor)
			draw({ {7.6f,18.7f}, {10.8f,12.5f}, {15.5f,18.7f} }, sf::PrimitiveType::Triangles);
		else
			draw({ {9.2f,15.6f}, {13.9f,21.86f}, {17.03f,15.6f} }, sf::PrimitiveType::Triangles);
		break;

	case ComponentType::mosfetN:
	case ComponentType::mosfetP:
		// Simbolo di un MOSFET ad arricchimento con il substrato collegato al source: gate
		// (terminale 0) come una piastra staccata dal canale, canale interrotto in tre tratti
		// (ad arricchimento: senza tensione sul gate non conduce), drain (1) in alto e source
		// (2) in basso. La freccia sul collegamento del substrato distingue il canale N
		// (rivolta verso il canale) dal canale P (rivolta verso l'esterno).
		draw({ {-20,0}, {-8,0} }, sf::PrimitiveType::Lines);
		draw({ {-8,-12}, {-8,12} }, sf::PrimitiveType::Lines);
		draw({ {-3,-14}, {-3,-7} }, sf::PrimitiveType::Lines);
		draw({ {-3,-3}, {-3,3} }, sf::PrimitiveType::Lines);
		draw({ {-3,7}, {-3,14} }, sf::PrimitiveType::Lines);
		draw({ {-3,-10}, {18,-10}, {18,-20} }, sf::PrimitiveType::LineStrip);
		draw({ {-3,10}, {18,10}, {18,20} }, sf::PrimitiveType::LineStrip);
		draw({ {-3,0}, {18,0}, {18,10} }, sf::PrimitiveType::LineStrip);
		if (GetComponentType() == ComponentType::mosfetN)
			draw({ {-2,0}, {6,-4}, {6,4} }, sf::PrimitiveType::Triangles);
		else
			draw({ {12,0}, {4,-4}, {4,4} }, sf::PrimitiveType::Triangles);
		break;

	case ComponentType::battery:
		// Due elementi in serie: piastra lunga (+) e corta (-), alternate
		draw({ {0,-20}, {0,-9} }, sf::PrimitiveType::Lines);
		draw({ {-11,-9}, {11,-9} }, sf::PrimitiveType::Lines);
		draw({ {-5,-4}, {5,-4} }, sf::PrimitiveType::Lines);
		draw({ {0,-4}, {0,-1}, {0,1}, {0,4} }, sf::PrimitiveType::Lines);
		draw({ {-11,4}, {11,4} }, sf::PrimitiveType::Lines);
		draw({ {-5,9}, {5,9} }, sf::PrimitiveType::Lines);
		draw({ {0,9}, {0,20} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::led:
	{
		// Il simbolo del diodo con due frecce verso l'esterno, del colore della luce
		draw({ {0,-20}, {0,-8} }, sf::PrimitiveType::Lines);
		draw({ {-8,-8}, {8,-8}, {0,8}, {-8,-8} }, sf::PrimitiveType::LineStrip);
		draw({ {-8,8}, {8,8} }, sf::PrimitiveType::Lines);
		draw({ {0,8}, {0,20} }, sf::PrimitiveType::Lines);

		static const sf::Color LIGHT[] = { sf::Color(255, 70, 60), sf::Color(255, 215, 0),
			sf::Color(60, 220, 90), sf::Color(70, 150, 255) };
		const sf::Color light = LIGHT[std::clamp(variant, 0, static_cast<int>(std::size(LIGHT)) - 1)];
		for (const float y : { -4.0f, 4.0f })
		{
			const sf::Vector2f arrow[] = { { 9.0f, y }, { 17.0f, y - 6.0f } };
			DrawLocalSegments(target, states, arrow, sf::PrimitiveType::Lines, light);
			const sf::Vector2f head[] = { { 17.0f, y - 6.0f }, { 12.5f, y - 5.5f }, { 15.5f, y - 1.5f } };
			DrawLocalSegments(target, states, head, sf::PrimitiveType::Triangles, light);
		}
		break;
	}

	case ComponentType::lamp:
		// Cerchio con una croce
		draw({ {0,-20}, {0,-12} }, sf::PrimitiveType::Lines);
		draw({ {0,12}, {0,20} }, sf::PrimitiveType::Lines);
		drawCircle(12.0f);
		draw({ {-8.5f,-8.5f}, {8.5f,8.5f} }, sf::PrimitiveType::Lines);
		draw({ {-8.5f,8.5f}, {8.5f,-8.5f} }, sf::PrimitiveType::Lines);
		break;

	case ComponentType::multimeter:
	{
		// Cerchio con la lettera di ciò che misura, V o A
		draw({ {0,-20}, {0,-14} }, sf::PrimitiveType::Lines);
		draw({ {0,14}, {0,20} }, sf::PrimitiveType::Lines);
		drawCircle(14.0f);

		// La lettera resta diritta comunque sia ruotato il componente
		sf::Transform upright;
		upright.translate({ GetPosition().x, GetPosition().y });
		sf::RenderStates letter;
		letter.transform = upright;
		if (variant == 0)
		{
			const sf::Vector2f v[] = { { -6.0f, -7.0f }, { 0.0f, 7.0f }, { 6.0f, -7.0f } };
			DrawLocalSegments(target, letter, v, sf::PrimitiveType::LineStrip, color);
		}
		else
		{
			const sf::Vector2f a[] = { { -6.0f, 7.0f }, { 0.0f, -7.0f }, { 6.0f, 7.0f } };
			DrawLocalSegments(target, letter, a, sf::PrimitiveType::LineStrip, color);
			const sf::Vector2f bar[] = { { -3.5f, 2.0f }, { 3.5f, 2.0f } };
			DrawLocalSegments(target, letter, bar, sf::PrimitiveType::Lines, color);
		}
		break;
	}

	default:
		break;
	}
}
