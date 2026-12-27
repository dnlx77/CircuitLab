#include <algorithm>
#include <cmath>
#include <sstream>
#include <imgui.h>

#include "UI/lab/LabView.h"
#include "UI/lab/BenchGeometry.h"
#include "UI/lab/BenchInfo.h"
#include "UI/lab/BenchParts.h"
#include "UI/SfmlVec.h"

namespace {
	using CircuitLab::ComponentType;
	using CircuitLab::TerminalRef;
	using CircuitLab::Vec2;
	using CircuitLab::Lab::Cable;
	using CircuitLab::Lab::PartState;
	using CircuitLab::Lab::Snapshot;

	constexpr float DRAWER_TITLE_HEIGHT = 30.0f;
	constexpr float DRAWER_MAX_ITEM_HEIGHT = 104.0f;
	constexpr int DRAWER_COLUMNS = 2;
	constexpr float DRAG_THRESHOLD = 5.0f;  // pixel: sotto è un click, non un trascinamento
	constexpr float ZOOM_MIN = 0.4f;
	constexpr float ZOOM_MAX = 2.5f;
	constexpr float WARNING_SECONDS = 4.0f;
	const Vec2 SELECTOR_OFFSET(0.0f, 8.0f); // il selettore del multimetro, rispetto al centro
	constexpr float SELECTOR_RADIUS = 20.0f;

	const sf::Color MAT(52, 86, 76);
	const sf::Color MAT_DOT(72, 112, 100);
	const sf::Color HIGHLIGHT(255, 222, 80);
	const sf::Color ALARM(255, 120, 90);

	float Distance(const Vec2 &a, const Vec2 &b) { return (a - b).Length(); }

	const PartState *FindPart(const Snapshot &snapshot, int id)
	{
		for (const PartState &part : snapshot.parts)
			if (part.id == id)
				return &part;
		return nullptr;
	}

	bool SameCable(const Cable &x, const Cable &y)
	{
		return (x.a == y.a && x.b == y.b) || (x.a == y.b && x.b == y.a);
	}

	bool HasCable(const Snapshot &snapshot, const Cable &cable)
	{
		return std::any_of(snapshot.cables.begin(), snapshot.cables.end(),
			[&](const Cable &c) { return SameCable(c, cable); });
	}

	Vec2 PostAt(const PartState &part, int terminal)
	{
		return CircuitLab::Lab::PostPosition(part.type, part.position, terminal);
	}

	// La spezzata di un cavetto, dal capo a al capo b; vuota se uno dei pezzi non c'è più
	std::vector<Vec2> CurveOf(const Snapshot &snapshot, const Cable &cable)
	{
		const PartState *a = FindPart(snapshot, cable.a.first);
		const PartState *b = FindPart(snapshot, cable.b.first);
		if (!a || !b)
			return {};
		return CircuitLab::Lab::CableCurve(
			PostAt(*a, cable.a.second), CircuitLab::Lab::PostDirection(a->type, cable.a.second),
			PostAt(*b, cable.b.second), CircuitLab::Lab::PostDirection(b->type, cable.b.second));
	}

	// Il punto dove si vede il pulsante per togliere il cavetto selezionato
	Vec2 MiddleOf(const std::vector<Vec2> &curve)
	{
		return curve.empty() ? Vec2() : curve[curve.size() / 2];
	}
}

CircuitLab::Lab::LabView::LabView(const sf::Font &font, Host host) : m_font(font), m_host(std::move(host))
{}

void CircuitLab::Lab::LabView::Reset()
{
	m_action = Action{};
	m_selectedPart.reset();
	m_selectedCable.reset();
	m_warning.clear();
}

void CircuitLab::Lab::LabView::ResetZoom()
{
	m_zoom = 1.0f;
	m_origin = Vec2();
}

void CircuitLab::Lab::LabView::Fit(Vec2 low, Vec2 high, Vec2 canvas, float top)
{
	constexpr float BOTTOM = 40.0f; // lo spazio degli avvisi
	const Vec2 free(canvas.x - DRAWER_WIDTH - 20.0f, canvas.y - top - BOTTOM);
	ResetZoom();
	if (low.x >= DRAWER_WIDTH && low.y >= top && high.x <= canvas.x && high.y <= canvas.y - BOTTOM)
		return;

	const Vec2 size = high - low;
	m_zoom = std::clamp(std::min({ 1.0f, free.x / std::max(size.x, 1.0f), free.y / std::max(size.y, 1.0f) }), ZOOM_MIN, 1.0f);
	// Al centro dello spazio libero
	const Vec2 screen(DRAWER_WIDTH + 10.0f + free.x / 2.0f, top + free.y / 2.0f);
	m_origin = (low + high) * 0.5f - screen * (1.0f / m_zoom);
}

void CircuitLab::Lab::LabView::SetCanvas(const sf::FloatRect &pixels, const sf::Vector2u &windowSize)
{
	m_canvas = pixels;
	m_windowSize = windowSize;
}

sf::View CircuitLab::Lab::LabView::View() const
{
	sf::View view(sf::FloatRect(ToSf(m_origin), { m_canvas.size.x / m_zoom, m_canvas.size.y / m_zoom }));
	view.setViewport(sf::FloatRect({ m_canvas.position.x / m_windowSize.x, m_canvas.position.y / m_windowSize.y },
		{ m_canvas.size.x / m_windowSize.x, m_canvas.size.y / m_windowSize.y }));
	return view;
}

CircuitLab::Vec2 CircuitLab::Lab::LabView::WorldAt(const sf::RenderWindow &window, sf::Vector2i pixel) const
{
	return FromSf(window.mapPixelToCoords(pixel, View()));
}

bool CircuitLab::Lab::LabView::InCanvas(sf::Vector2i pixel) const
{
	return m_canvas.contains(sf::Vector2f(pixel));
}

bool CircuitLab::Lab::LabView::InDrawer(sf::Vector2i pixel) const
{
	return InCanvas(pixel) && pixel.x < m_canvas.position.x + DRAWER_WIDTH;
}

float CircuitLab::Lab::LabView::DrawerItemHeight() const
{
	const int rows = (static_cast<int>(std::size(BENCH_PARTS)) + DRAWER_COLUMNS - 1) / DRAWER_COLUMNS;
	return std::min(DRAWER_MAX_ITEM_HEIGHT, (m_canvas.size.y - DRAWER_TITLE_HEIGHT) / rows);
}

std::optional<CircuitLab::ComponentType> CircuitLab::Lab::LabView::DrawerItemAt(sf::Vector2i pixel) const
{
	if (!InDrawer(pixel))
		return std::nullopt;
	const float y = pixel.y - m_canvas.position.y - DRAWER_TITLE_HEIGHT;
	const int row = static_cast<int>(std::floor(y / DrawerItemHeight()));
	const int column = std::min(DRAWER_COLUMNS - 1,
		static_cast<int>((pixel.x - m_canvas.position.x) / (DRAWER_WIDTH / DRAWER_COLUMNS)));
	const int index = row * DRAWER_COLUMNS + column;
	if (row < 0 || index >= static_cast<int>(std::size(BENCH_PARTS)))
		return std::nullopt;
	return BENCH_PARTS[index];
}

// In ordine di precedenza: morsetti, spinotti, corpo dei pezzi (quello disegnato per ultimo sta
// sopra), cavetti
CircuitLab::Lab::LabView::Hit CircuitLab::Lab::LabView::HitTest(const Snapshot &snapshot, Vec2 p) const
{
	Hit hit;

	for (auto part = snapshot.parts.rbegin(); part != snapshot.parts.rend(); ++part)
		for (int i = 0; i < static_cast<int>(ShapeOf(part->type).posts.size()); i++)
			if (Distance(PostAt(*part, i), p) <= POST_CLICK)
			{
				hit.post = TerminalRef{ part->id, i };
				return hit;
			}

	for (auto cable = snapshot.cables.rbegin(); cable != snapshot.cables.rend(); ++cable)
	{
		std::vector<Vec2> curve = CurveOf(snapshot, *cable);
		if (curve.empty())
			continue;
		for (int end = 0; end < 2; end++)
		{
			if (Distance(PointAlong(curve, PLUG_DISTANCE), p) <= PLUG_CLICK)
			{
				hit.plug = std::make_pair(*cable, end);
				return hit;
			}
			std::reverse(curve.begin(), curve.end());
		}
	}

	for (auto part = snapshot.parts.rbegin(); part != snapshot.parts.rend(); ++part)
	{
		const Vec2 half = ShapeOf(part->type).size * 0.5f;
		if (std::abs(p.x - part->position.x) <= half.x && std::abs(p.y - part->position.y) <= half.y)
		{
			hit.part = part->id;
			return hit;
		}
	}

	for (auto cable = snapshot.cables.rbegin(); cable != snapshot.cables.rend(); ++cable)
		if (DistanceToPolyline(p, CurveOf(snapshot, *cable)) <= CABLE_CLICK)
		{
			hit.cable = *cable;
			return hit;
		}

	return hit;
}

void CircuitLab::Lab::LabView::HandleEvent(const sf::Event &event, const sf::RenderWindow &window)
{
	if (const auto *pressed = event.getIf<sf::Event::MouseButtonPressed>())
		Press(*pressed, window);
	else if (const auto *moved = event.getIf<sf::Event::MouseMoved>())
		Move(moved->position, window);
	else if (const auto *released = event.getIf<sf::Event::MouseButtonReleased>())
	{
		if (released->button == sf::Mouse::Button::Left && m_action.gesture != Gesture::pan)
			Release(released->position, window);
		else if (released->button == sf::Mouse::Button::Middle && m_action.gesture == Gesture::pan)
			m_action = Action{};
	}
	else if (const auto *wheel = event.getIf<sf::Event::MouseWheelScrolled>())
	{
		if (ImGui::GetIO().WantCaptureMouse || !InCanvas(wheel->position) || InDrawer(wheel->position))
			return;
		// Il punto sotto il mouse resta fermo
		const Vec2 before = WorldAt(window, wheel->position);
		m_zoom = std::clamp(m_zoom * (wheel->delta > 0 ? 1.1f : 1.0f / 1.1f), ZOOM_MIN, ZOOM_MAX);
		m_origin += before - WorldAt(window, wheel->position);
	}
	else if (const auto *key = event.getIf<sf::Event::KeyPressed>())
	{
		if (key->code == sf::Keyboard::Key::Delete && !ImGui::GetIO().WantTextInput && m_action.gesture == Gesture::none)
			DeleteSelected();
		else if (key->code == sf::Keyboard::Key::Escape)
		{
			m_action = Action{};
			m_selectedPart.reset();
			m_selectedCable.reset();
		}
	}
	else if (event.is<sf::Event::FocusLost>())
		m_action = Action{};
}

void CircuitLab::Lab::LabView::Press(const sf::Event::MouseButtonPressed &event, const sf::RenderWindow &window)
{
	const sf::Vector2i pixel = event.position;
	m_mousePixel = pixel;
	if (ImGui::GetIO().WantCaptureMouse || !InCanvas(pixel))
		return;

	if (event.button == sf::Mouse::Button::Middle)
	{
		m_action = Action{};
		m_action.gesture = Gesture::pan;
		m_action.startPixel = pixel;
		return;
	}
	if (event.button == sf::Mouse::Button::Right)
	{
		m_action = Action{}; // annulla il gesto in corso
		return;
	}
	if (event.button != sf::Mouse::Button::Left)
		return;

	const Snapshot snapshot = m_host.snapshot();
	const Vec2 p = WorldAt(window, pixel);

	// Secondo click di un cavetto avviato con un click
	if (m_action.gesture == Gesture::cable && m_action.sticky)
	{
		const TerminalRef from = m_action.from;
		m_action = Action{};
		const Hit target = InDrawer(pixel) ? Hit{} : HitTest(snapshot, p);
		if (target.post)
		{
			if (*target.post != from)
				TryConnect(snapshot, from, *target.post);
			return;
		}
	}

	m_action = Action{};
	m_action.startPixel = pixel;

	if (InDrawer(pixel))
	{
		if (const auto type = DrawerItemAt(pixel))
		{
			m_action.gesture = Gesture::newPart;
			m_action.type = *type;
		}
		return;
	}

	// Il pulsante per togliere il cavetto selezionato
	if (m_selectedCable && HasCable(snapshot, *m_selectedCable) &&
		Distance(MiddleOf(CurveOf(snapshot, *m_selectedCable)), p) <= 11.0f)
	{
		DeleteSelected();
		return;
	}

	const Hit hit = HitTest(snapshot, p);
	m_selectedCable.reset();
	m_selectedPart.reset();

	if (hit.post)
	{
		m_action.gesture = Gesture::cable;
		m_action.from = *hit.post;
	}
	else if (hit.plug)
	{
		const auto &[cable, end] = *hit.plug;
		m_action.gesture = Gesture::plug;
		m_action.cable = cable;
		m_action.from = end == 0 ? cable.b : cable.a;
	}
	else if (hit.part)
	{
		const PartState *part = FindPart(snapshot, *hit.part);
		m_action.gesture = Gesture::part;
		m_action.partId = part->id;
		m_action.grab = p - part->position;
		m_action.onSelector = part->type == ComponentType::multimeter &&
			Distance(part->position + SELECTOR_OFFSET, p) <= SELECTOR_RADIUS;
		m_selectedPart = part->id;
	}
	else if (hit.cable)
		m_selectedCable = *hit.cable;
}

void CircuitLab::Lab::LabView::Move(sf::Vector2i pixel, const sf::RenderWindow &window)
{
	const sf::Vector2i previous = m_mousePixel;
	m_mousePixel = pixel;
	if (m_action.gesture == Gesture::none)
		return;

	if (m_action.gesture == Gesture::pan)
	{
		m_origin += Vec2(static_cast<float>(previous.x - pixel.x), static_cast<float>(previous.y - pixel.y)) * (1.0f / m_zoom);
		return;
	}

	const sf::Vector2i delta = pixel - m_action.startPixel;
	const bool starting = !m_action.moved &&
		std::hypot(static_cast<float>(delta.x), static_cast<float>(delta.y)) > DRAG_THRESHOLD;
	if (starting)
	{
		m_action.moved = true;
		if (m_action.gesture == Gesture::part)
			m_host.beginEdit(); // una sola voce di annulla per tutto il trascinamento
	}

	if (m_action.gesture == Gesture::part && m_action.moved)
		m_host.movePart(m_action.partId, WorldAt(window, pixel) - m_action.grab);
}

void CircuitLab::Lab::LabView::Release(sf::Vector2i pixel, const sf::RenderWindow &window)
{
	m_mousePixel = pixel;
	const Action action = m_action;
	if (action.gesture == Gesture::none || (action.gesture == Gesture::cable && action.sticky))
		return;
	m_action = Action{};

	const Snapshot snapshot = m_host.snapshot();
	const Vec2 p = WorldAt(window, pixel);
	const bool onBench = InCanvas(pixel) && !InDrawer(pixel);
	const std::optional<TerminalRef> target = onBench ? HitTest(snapshot, p).post : std::nullopt;

	switch (action.gesture)
	{
	case Gesture::newPart:
		if (action.moved && onBench)
		{
			m_host.beginEdit();
			m_host.addPart(action.type, p);
		}
		else if (!action.moved)
		{
			// Un click sul cassetto: il pezzo va nel primo posto libero in vista
			std::vector<Occupied> occupied;
			for (const PartState &part : snapshot.parts)
				occupied.push_back({ part.position, ShapeOf(part.type).size });
			const Vec2 desired = m_origin + Vec2(m_canvas.size.x * 0.45f, m_canvas.size.y * 0.35f) * (1.0f / m_zoom);
			const Vec2 minimum = m_origin + Vec2(DRAWER_WIDTH + 70.0f, 90.0f) * (1.0f / m_zoom);
			m_host.beginEdit();
			m_host.addPart(action.type, FindFreeSpot(desired, ShapeOf(action.type).size, occupied, minimum));
		}
		break;

	case Gesture::part:
	{
		const PartState *part = FindPart(snapshot, action.partId);
		if (!part)
			break;
		if (action.moved)
		{
			if (InDrawer(pixel))
			{
				m_host.removePart(action.partId); // rimesso nel cassetto
				m_selectedPart.reset();
			}
		}
		else if (part->type == ComponentType::switchComponent || part->type == ComponentType::changeoverSwitch)
		{
			m_host.beginEdit();
			m_host.toggleSwitch(action.partId);
		}
		else if (action.onSelector)
		{
			m_host.beginEdit();
			m_host.setValue(action.partId, ComponentValue::meterMode, part->variant == 0 ? 1.0 : 0.0);
		}
		break;
	}

	case Gesture::cable:
		if (target && *target != action.from)
			TryConnect(snapshot, action.from, *target);
		else if (!action.moved)
		{
			// Click su un morsetto: il cavetto segue il mouse fino al click successivo
			m_action = action;
			m_action.sticky = true;
		}
		break;

	case Gesture::plug:
	{
		if (!action.moved)
		{
			m_selectedCable = action.cable;
			break;
		}
		if (!HasCable(snapshot, action.cable))
			break;
		const TerminalRef original = action.cable.a == action.from ? action.cable.b : action.cable.a;
		if (target && *target == original)
			break; // rimesso dov'era
		if (target && *target != action.from && target->first == action.from.first)
		{
			Warn("Un cavetto non puo' unire due morsetti dello stesso pezzo");
			break;
		}
		m_host.beginEdit();
		m_host.disconnect(action.cable.a, action.cable.b);
		if (target && *target != action.from && !HasCable(snapshot, Cable{ action.from, *target }))
			m_host.connect(action.from, *target);
		break;
	}

	default:
		break;
	}
}

void CircuitLab::Lab::LabView::TryConnect(const Snapshot &snapshot, TerminalRef a, TerminalRef b)
{
	if (a.first == b.first)
		Warn("Un cavetto non puo' unire due morsetti dello stesso pezzo");
	else if (HasCable(snapshot, Cable{ a, b }))
		Warn("Questi due morsetti sono gia' collegati");
	else
	{
		m_host.beginEdit();
		m_host.connect(a, b);
	}
}

void CircuitLab::Lab::LabView::DeleteSelected()
{
	const Snapshot snapshot = m_host.snapshot();
	if (m_selectedCable && HasCable(snapshot, *m_selectedCable))
	{
		m_host.beginEdit();
		m_host.disconnect(m_selectedCable->a, m_selectedCable->b);
	}
	else if (m_selectedPart && FindPart(snapshot, *m_selectedPart))
	{
		m_host.beginEdit();
		m_host.removePart(*m_selectedPart);
	}
	m_selectedCable.reset();
	m_selectedPart.reset();
}

void CircuitLab::Lab::LabView::Warn(std::string text)
{
	m_warning = std::move(text);
	m_warningClock.restart();
}

bool CircuitLab::Lab::LabView::HasWarning() const
{
	return !m_warning.empty() && m_warningClock.getElapsedTime().asSeconds() < WARNING_SECONDS;
}

std::string CircuitLab::Lab::LabView::StatusText() const
{
	if (HasWarning())
		return m_warning;
	if (m_action.gesture == Gesture::cable && m_action.sticky)
		return "Clicca sul morsetto da collegare (Esc per lasciare il cavetto)";
	if (m_selectedCable)
		return "Canc o la X per togliere il cavetto";
	return "Trascina i pezzi dal cassetto; trascina da un morsetto a un altro per collegarli";
}

void CircuitLab::Lab::LabView::DrawBench(sf::RenderWindow &window) const
{
	const Vec2 size(m_canvas.size.x / m_zoom, m_canvas.size.y / m_zoom);
	sf::RectangleShape mat(ToSf(size));
	mat.setPosition(ToSf(m_origin));
	mat.setFillColor(MAT);
	window.draw(mat);

	// Puntini, come sul tappetino di un banco
	constexpr float STEP = 40.0f;
	sf::VertexArray dots(sf::PrimitiveType::Triangles);
	for (float x = std::floor(m_origin.x / STEP) * STEP; x < m_origin.x + size.x; x += STEP)
		for (float y = std::floor(m_origin.y / STEP) * STEP; y < m_origin.y + size.y; y += STEP)
			for (const sf::Vector2f corner : { sf::Vector2f(-1.5f, -1.5f), sf::Vector2f(1.5f, -1.5f), sf::Vector2f(1.5f, 1.5f),
				sf::Vector2f(-1.5f, -1.5f), sf::Vector2f(1.5f, 1.5f), sf::Vector2f(-1.5f, 1.5f) })
				dots.append(sf::Vertex{ sf::Vector2f(x, y) + corner, MAT_DOT });
	window.draw(dots);
}

void CircuitLab::Lab::LabView::DrawCables(sf::RenderWindow &window, const Snapshot &snapshot, Vec2 mouse) const
{
	// Un cavetto con i suoi spinotti
	auto drawCable = [&](const std::vector<Vec2> &curve, sf::Color color, bool selected, bool plugAtEnd)
	{
		if (curve.empty())
			return;
		if (selected)
			DrawThickLine(window, curve, 11.0f, HIGHLIGHT);
		DrawThickLine(window, curve, 7.0f, sf::Color(20, 20, 20, 255)); // bordo, per staccarlo dallo sfondo
		DrawThickLine(window, curve, 5.0f, color);

		std::vector<Vec2> reversed(curve.rbegin(), curve.rend());
		for (const std::vector<Vec2> *line : { &curve, plugAtEnd ? &std::as_const(reversed) : nullptr })
		{
			if (!line)
				continue;
			const std::vector<Vec2> plug{ PointAlong(*line, 4.0f), PointAlong(*line, PLUG_DISTANCE + 6.0f) };
			DrawThickLine(window, plug, 12.0f, sf::Color(20, 20, 20));
			DrawThickLine(window, plug, 9.0f, color);
		}
	};

	for (const Cable &cable : snapshot.cables)
	{
		if (m_action.gesture == Gesture::plug && m_action.moved && SameCable(cable, m_action.cable))
			continue; // lo si sta staccando: si disegna col capo in mano
		const PartState *a = FindPart(snapshot, cable.a.first);
		const PartState *b = FindPart(snapshot, cable.b.first);
		if (!a || !b)
			continue;
		drawCable(CurveOf(snapshot, cable), CableColor(cable, a->type, b->type),
			m_selectedCable && SameCable(cable, *m_selectedCable), true);
	}

	// Il cavetto in mano
	const bool holding = (m_action.gesture == Gesture::cable && (m_action.moved || m_action.sticky)) ||
		(m_action.gesture == Gesture::plug && m_action.moved);
	if (holding)
		if (const PartState *from = FindPart(snapshot, m_action.from.first))
		{
			const Hit under = HitTest(snapshot, mouse);
			if (under.post)
				if (const PartState *to = FindPart(snapshot, under.post->first))
				{
					sf::CircleShape ring(POST_RADIUS + 5.0f);
					ring.setOrigin({ POST_RADIUS + 5.0f, POST_RADIUS + 5.0f });
					ring.setPosition(ToSf(PostAt(*to, under.post->second)));
					ring.setFillColor(sf::Color::Transparent);
					ring.setOutlineColor(HIGHLIGHT);
					ring.setOutlineThickness(3.0f);
					window.draw(ring);
				}
			drawCable(CableCurve(PostAt(*from, m_action.from.second), PostDirection(from->type, m_action.from.second), mouse, Vec2()),
				sf::Color(240, 196, 24), false, false);
		}

	// La X sul cavetto selezionato
	if (m_selectedCable && HasCable(snapshot, *m_selectedCable))
	{
		const Vec2 middle = MiddleOf(CurveOf(snapshot, *m_selectedCable));
		sf::CircleShape button(10.0f);
		button.setOrigin({ 10.0f, 10.0f });
		button.setPosition(ToSf(middle));
		button.setFillColor(sf::Color(200, 50, 40));
		button.setOutlineColor(sf::Color::White);
		button.setOutlineThickness(1.5f);
		window.draw(button);
		DrawThickLine(window, { middle + Vec2(-4, -4), middle + Vec2(4, 4) }, 2.5f, sf::Color::White);
		DrawThickLine(window, { middle + Vec2(-4, 4), middle + Vec2(4, -4) }, 2.5f, sf::Color::White);
	}
}

void CircuitLab::Lab::LabView::DrawDrawer(sf::RenderWindow &window) const
{
	const float left = m_canvas.position.x;
	const float top = m_canvas.position.y;
	const bool putAway = m_action.gesture == Gesture::part && m_action.moved && InDrawer(m_mousePixel);

	sf::RectangleShape back({ DRAWER_WIDTH, m_canvas.size.y });
	back.setPosition({ left, top });
	back.setFillColor(putAway ? sf::Color(110, 52, 44) : sf::Color(92, 66, 46));
	window.draw(back);
	DrawLabel(window, m_font, putAway ? "Lascia per togliere" : "Cassetto",
		{ left + DRAWER_WIDTH / 2.0f, top + DRAWER_TITLE_HEIGHT / 2.0f }, 14, sf::Color::White);

	const float height = DrawerItemHeight();
	const float width = DRAWER_WIDTH / DRAWER_COLUMNS;
	for (size_t i = 0; i < std::size(BENCH_PARTS); i++)
	{
		const ComponentType type = BENCH_PARTS[i];
		const sf::Vector2f center(left + width * (static_cast<float>(i % DRAWER_COLUMNS) + 0.5f),
			top + DRAWER_TITLE_HEIGHT + height * (static_cast<float>(i / DRAWER_COLUMNS) + 0.5f));
		const bool hovered = DrawerItemAt(m_mousePixel) == type && m_action.gesture == Gesture::none;
		DrawRoundedBox(window, center, { width - 6.0f, height - 6.0f }, 7.0f,
			hovered ? sf::Color(152, 118, 86) : sf::Color(124, 94, 68));

		// Il pezzo in piccolo, sopra al suo nome
		PartState sample;
		sample.type = type;
		sample.values = { { ComponentValue::voltage, 9.0 }, { ComponentValue::resistance, 1000.0 },
			{ ComponentValue::amplitude, 5.0 }, { ComponentValue::frequency, 1.0 } };
		sample.waveForm = WaveFormType::sineWaveForm;
		sample.switchClosed = false;
		const Vec2 size = ShapeOf(type).size;
		const float scale = std::min((height - 30.0f) / (size.y + 8.0f), (width - 14.0f) / (size.x + 8.0f));
		sf::RenderStates states;
		states.transform.translate({ center.x, center.y - 9.0f });
		states.transform.scale({ scale, scale });
		DrawPart(window, m_font, sample, states);

		const std::string name = type == ComponentType::electrolytic ? "Elettrolitico" : PartName(type);
		DrawLabel(window, m_font, name, { center.x, center.y + height / 2.0f - 13.0f }, 11, sf::Color::White);
	}
}

void CircuitLab::Lab::LabView::Draw(sf::RenderWindow &window)
{
	const Snapshot snapshot = m_host.snapshot();
	const sf::View view = View();
	const Vec2 mouse = WorldAt(window, m_mousePixel);
	const Life life = ComputeLife(snapshot, m_host.power(), m_level);

	window.setView(view);
	DrawBench(window);

	for (const PartState &part : snapshot.parts)
	{
		sf::RenderStates states;
		states.transform.translate(ToSf(part.position));
		const PartLife partLife = life.Of(part.id);
		const sf::Vector2f box = ToSf(ShapeOf(part.type).size) + sf::Vector2f(14.0f, 14.0f);
		if (partLife.overload)
			DrawRoundedBox(window, {}, box, 12.0f, sf::Color(230, 60, 40, 70), states, ALARM, 3.0f);
		if (m_selectedPart == part.id)
			DrawRoundedBox(window, {}, box, 12.0f, sf::Color::Transparent, states, HIGHLIGHT, 2.0f);
		DrawPart(window, m_font, part, states, partLife);
	}

	DrawCables(window, snapshot, mouse);
	for (const PartState &part : snapshot.parts)
	{
		sf::RenderStates states;
		states.transform.translate(ToSf(part.position));
		DrawPartLabel(window, m_font, part, states, life.Of(part.id));
	}
	if (m_level == Level::middleSchool)
		for (const PartState &part : snapshot.parts)
			DrawBadge(window, part, life.Of(part.id));

	// Cassetto in pixel di finestra, poi il pezzo che se ne sta tirando fuori
	window.setView(sf::View(sf::FloatRect({ 0.0f, 0.0f }, sf::Vector2f(m_windowSize))));
	DrawDrawer(window);
	DrawWarnings(window, life.warnings);

	if (m_action.gesture == Gesture::newPart && m_action.moved)
	{
		PartState ghost;
		ghost.type = m_action.type;
		ghost.values = { { ComponentValue::voltage, 9.0 }, { ComponentValue::resistance, 1000.0 } };
		sf::RenderStates states;
		states.transform.translate(sf::Vector2f(m_mousePixel));
		states.transform.scale({ m_zoom, m_zoom });
		DrawPart(window, m_font, ghost, states);
	}
}

// Alle medie lo stato di LED, lampadine e condensatori si legge anche a parole, sopra al pezzo
void CircuitLab::Lab::LabView::DrawBadge(sf::RenderWindow &window, const PartState &part, const PartLife &life) const
{
	const std::string word = StateWord(part, life);
	if (word.empty())
		return;

	constexpr unsigned int SIZE = 13;
	const sf::Text measure(m_font, sf::String::fromUtf8(word.begin(), word.end()), SIZE);
	const sf::Vector2f box(measure.getLocalBounds().size.x + 18.0f, 20.0f);
	const sf::Vector2f center = ToSf(part.position) - sf::Vector2f(0.0f, ShapeOf(part.type).size.y / 2.0f + 14.0f);
	DrawRoundedBox(window, center, box, 9.0f, life.overload ? sf::Color(150, 36, 28) : sf::Color(255, 226, 110));
	DrawLabel(window, m_font, word, center, SIZE, life.overload ? sf::Color::White : sf::Color(60, 40, 0));
}

// Alle medie non si scrivono numeri: si sceglie un pezzo tra quelli pronti
void CircuitLab::Lab::LabView::DrawChoices(const PartState &part)
{
	DrawValueCombo(part, ChoiceTitle(part.type), ChoicesFor(part.type));
}

void CircuitLab::Lab::LabView::DrawGeneratorChoices(const PartState &part)
{
	const char *current = "altro";
	for (const WaveChoice &wave : WaveChoices())
		if (wave.type == part.waveForm)
			current = wave.label;
	ImGui::SetNextItemWidth(130.0f);
	if (ImGui::BeginCombo("Segnale", current))
	{
		for (const WaveChoice &wave : WaveChoices())
			if (ImGui::Selectable(wave.label, wave.type == part.waveForm) && wave.type != part.waveForm)
			{
				m_host.beginEdit();
				m_host.setWaveForm(part.id, wave.type);
			}
		ImGui::EndCombo();
	}
	DrawValueCombo(part, "Tensione", GeneratorVolts(part.waveForm));
	if (part.waveForm != WaveFormType::dcWaveForm)
		DrawValueCombo(part, "Frequenza", GeneratorHertz());
}

void CircuitLab::Lab::LabView::DrawValueCombo(const PartState &part, const char *title, const std::vector<Choice> &choices)
{
	const int current = ChoiceOf(part, choices);
	ImGui::SetNextItemWidth(130.0f);
	// Un valore arrivato dallo schema o dall'altro livello può non essere tra quelli pronti
	if (!ImGui::BeginCombo(title, current >= 0 ? choices[current].label : "altro"))
		return;
	for (int i = 0; i < static_cast<int>(choices.size()); i++)
		if (ImGui::Selectable(choices[i].label, i == current) && i != current)
		{
			m_host.beginEdit();
			for (const auto &[key, value] : choices[i].values)
				m_host.setValue(part.id, key, value);
		}
	ImGui::EndCombo();
}

// Gli avvisi a parole, in basso al centro del banco
void CircuitLab::Lab::LabView::DrawWarnings(sf::RenderWindow &window, const std::vector<std::string> &warnings) const
{
	constexpr unsigned int SIZE = 15;
	constexpr float LINE = 19.0f, PADDING = 6.0f, GAP = 6.0f;
	const float centre = m_canvas.position.x + DRAWER_WIDTH + (m_canvas.size.x - DRAWER_WIDTH) / 2.0f;
	const float widest = m_canvas.size.x - DRAWER_WIDTH - 40.0f;
	auto widthOf = [this](const std::string &line)
	{
		return sf::Text(m_font, sf::String::fromUtf8(line.begin(), line.end()), SIZE).getLocalBounds().size.x;
	};

	// Dal basso: l'ultimo avviso sta in fondo, e ognuno va a capo se non sta nel banco
	float bottom = m_canvas.position.y + m_canvas.size.y - 12.0f;
	for (auto it = warnings.rbegin(); it != warnings.rend(); ++it)
	{
		std::vector<std::string> lines{ "" };
		std::istringstream words(*it);
		for (std::string word; words >> word;)
		{
			const std::string longer = lines.back().empty() ? word : lines.back() + " " + word;
			if (lines.back().empty() || widthOf(longer) <= widest)
				lines.back() = longer;
			else
				lines.push_back(word);
		}

		float width = 0.0f;
		for (const std::string &line : lines)
			width = std::max(width, widthOf(line));
		const float height = LINE * static_cast<float>(lines.size()) + 2.0f * PADDING;
		DrawRoundedBox(window, { centre, bottom - height / 2.0f }, { width + 30.0f, height }, 8.0f, sf::Color(140, 40, 30, 235),
			sf::RenderStates::Default, ALARM, 2.0f);
		for (size_t i = 0; i < lines.size(); i++)
			DrawLabel(window, m_font, lines[i], { centre, bottom - height + PADDING + LINE * (static_cast<float>(i) + 0.5f) },
				SIZE, sf::Color::White);
		bottom -= height + GAP;
	}
}

void CircuitLab::Lab::LabView::DrawGui()
{
	if (!m_selectedPart || (m_action.gesture == Gesture::part && m_action.moved))
		return;

	const Snapshot snapshot = m_host.snapshot();
	const PartState *part = FindPart(snapshot, *m_selectedPart);
	if (!part)
	{
		m_selectedPart.reset();
		return;
	}

	ImGui::SetNextWindowPos({ m_canvas.position.x + m_canvas.size.x - 10.0f, m_canvas.position.y + 10.0f },
		ImGuiCond_Always, { 1.0f, 0.0f });
	ImGui::SetNextWindowSizeConstraints({ 250.0f, 0.0f }, { FLT_MAX, FLT_MAX });
	const std::string title = std::string(ComponentPrefix(part->type)) + std::to_string(part->id) + " - " +
		PartName(part->type) + "###labPart";
	bool open = true;
	const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
	if (ImGui::Begin(title.c_str(), &open, flags))
	{
		// Alle medie niente numeri: si sceglie tra i pezzi pronti, se ce n'è più d'uno
		if (m_level != Level::middleSchool)
			m_host.drawValueFields(part->id);
		else if (part->type == ComponentType::voltageGenerator)
			DrawGeneratorChoices(*part);
		else if (!ChoicesFor(part->type).empty())
			DrawChoices(*part);

		const Power power = m_host.power();
		const Life life = ComputeLife(snapshot, power, m_level);
		ImGui::Separator();
		for (const std::string &line : DescribePart(*part, power, life.Of(part->id), m_level))
			ImGui::TextUnformatted(line.c_str());
		ImGui::Separator();

		if (part->type == ComponentType::switchComponent || part->type == ComponentType::changeoverSwitch)
			ImGui::TextUnformatted("Clicca sul pezzo per azionarlo");
		if (ImGui::Button("Togli dal banco (Canc)"))
			DeleteSelected();
	}
	ImGui::End();
	if (!open)
		m_selectedPart.reset();
}
