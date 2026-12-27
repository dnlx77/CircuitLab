// La parte di UI che lega lo schema al banco del laboratorio. Il circuito è uno solo: il banco
// ne mostra i componenti e i collegamenti (i cavetti) e li modifica; qui si tiene allineato il
// disegno dello schema, che ha in più le sue viste dei componenti e i suoi fili.
#include <algorithm>
#include <cfloat>
#include <optional>
#include <imgui.h>

#include "Common/SimulationSettings.h"
#include "UI/SchemaLayout.h"
#include "UI/UI.h"
#include "UI/lab/BenchArrange.h"
#include "UI/lab/BenchGeometry.h"

namespace {
	// Sul banco, lo spazio lasciato in alto alla spiegazione di un esempio
	constexpr float BENCH_DESCRIPTION_HEIGHT = 180.0f;
}

void CircuitLab::UI::CreateLabView()
{
	Lab::LabView::Host host;
	host.snapshot = [this]() { return LabSnapshot(); };
	host.beginEdit = [this]() { PushUndo(); };
	host.addPart = [this](ComponentType type, Vec2 position) { LabAddPart(type, position); };
	host.removePart = [this](int compId) { LabRemovePart(compId); };
	host.movePart = [this](int compId, Vec2 position)
	{
		for (ComponentView &view : m_componentViewList)
			if (view.GetComponentLink() == compId)
				view.SetBenchPosition(position);
	};
	host.connect = [this](TerminalRef a, TerminalRef b)
	{
		if (m_onCreateLink(a.first, a.second, b.first, b.second))
			ArrangeSchemaView();
	};
	host.disconnect = [this](TerminalRef a, TerminalRef b)
	{
		m_onDisconnect(a.first, a.second, b.first, b.second);
		ArrangeSchemaView();
	};
	host.toggleSwitch = [this](int compId) { m_onToggleSwitch(compId); };
	host.setValue = [this](int compId, ComponentValue key, double value)
	{
		std::map<ComponentValue, double> values = m_onGetComponentValues(compId);
		values[key] = value;
		m_onSetComponentValues(compId, values);
	};
	host.setWaveForm = [this](int compId, WaveFormType type) { SetBenchWaveForm(compId, type); };
	host.drawValueFields = [this](int compId)
	{
		ImGui::PushItemWidth(100.0f);
		ImGui::PushID(compId);
		DrawComponentValueFields(compId);
		ImGui::PopID();
		ImGui::PopItemWidth();
	};
	host.power = [this]()
	{
		Lab::Power power;
		power.on = m_onGetSimulationStatus() != SimulationStatus::stopped;
		power.result = m_simulationOutput.simRes;
		power.terminalCurrent = m_simulationOutput.terminalCurrent;
		power.stats = m_simulationOutput.stats;
		for (const ComponentView &view : m_componentViewList)
			if (view.GetComponentType() == ComponentType::voltageGenerator &&
				m_onGetWaveFormType(view.GetComponentLink()) != WaveFormType::dcWaveForm)
				power.alternating = true;
		for (const auto &[terminal, current] : m_simulationOutput.terminalCurrent)
			if (terminal.second == 0)
				power.current[terminal.first] = current;

		// La tensione ai capi dei pezzi a due terminali, per quelli collegati da entrambi i lati
		auto voltageAt = [this](int node) -> std::optional<double>
		{
			if (node == 0)
				return 0.0;
			const auto it = m_simulationOutput.nodeVoltages.find(node);
			return it == m_simulationOutput.nodeVoltages.end() ? std::nullopt : std::optional<double>(it->second);
		};
		for (const ComponentView &view : m_componentViewList)
		{
			const std::vector<int> nodes = m_onGetCompTerminalId(view.GetComponentLink());
			if (nodes.size() != 2)
				continue;
			const auto first = voltageAt(nodes[0]), second = voltageAt(nodes[1]);
			if (first && second)
				power.voltage[view.GetComponentLink()] = *first - *second;
		}
		return power;
	};
	m_lab = std::make_unique<Lab::LabView>(m_font, std::move(host));
}

void CircuitLab::UI::SetLabActive(bool active)
{
	if (active == m_labActive || (active && !CircuitFitsBench()))
		return;
	m_labActive = active;

	// Nessun gesto resta a metà passando da una vista all'altra
	m_selectedComponent.Reset();
	m_selectedComponentIds.clear();
	m_selectedNodeViewIds.clear();
	m_selectingRect = false;
	m_panning = false;
	m_placingType.reset();
	m_lab->Reset();

	if (m_onSetBenchMode)
		m_onSetBenchMode(active);
	SetBenchTiming(active);
	CreateLinkViewCurrentList();
	if (!active)
		CreateLinkParticlesList();
}

void CircuitLab::UI::SetBenchWaveForm(int compId, WaveFormType type)
{
	const std::map<ComponentValue, double> before = m_onGetComponentValues(compId);
	auto previous = [&before](ComponentValue key, double fallback)
	{
		const auto it = before.find(key);
		return it != before.end() && it->second != 0.0 ? it->second : fallback;
	};
	const double volts = previous(ComponentValue::amplitude, previous(ComponentValue::voltage, 5.0));
	const double hertz = previous(ComponentValue::frequency, 1.0);

	m_onSetWaveFormType(compId, type);
	std::map<ComponentValue, double> values = m_onGetComponentValues(compId);
	for (auto &[key, value] : values)
		if (key == ComponentValue::voltage || key == ComponentValue::amplitude)
			value = volts;
		else if (key == ComponentValue::frequency)
			value = hertz;
	m_onSetComponentValues(compId, values);
}

// Sul banco passo e velocità sono nascosti: quelli lasciati dallo schema (un microsecondo, al
// rallentatore) falserebbero cariche e scariche dei condensatori
void CircuitLab::UI::SetBenchTiming(bool bench)
{
	auto apply = [this](int step, int speed)
	{
		if (speed != m_simSpeedIndex)
		{
			m_simSpeedIndex = speed;
			m_onSetSimSpeed(SPEEDS[speed].multiplier);
		}
		if (step != m_hSimIndex)
		{
			m_hSimIndex = step;
			m_onSetHSim(TIMESTEPS[step].seconds);
		}
	};

	if (bench)
	{
		m_schemaTiming = std::make_pair(m_hSimIndex, m_simSpeedIndex);
		apply(static_cast<int>(DEFAULT_TIMESTEP_INDEX), static_cast<int>(DEFAULT_SPEED_INDEX));
	}
	else if (m_schemaTiming)
	{
		apply(m_schemaTiming->first, m_schemaTiming->second);
		m_schemaTiming.reset();
	}
}

// Il banco non ha ancora tutti i componenti: un circuito che ne usa altri resta nello schema
bool CircuitLab::UI::CircuitFitsBench()
{
	std::vector<ComponentType> missing;
	for (const ComponentView &view : m_componentViewList)
	{
		const ComponentType type = view.GetComponentType();
		if (!Lab::IsOnBench(type) && std::find(missing.begin(), missing.end(), type) == missing.end())
			missing.push_back(type);
	}
	if (missing.empty())
		return true;
	m_benchRefusal = std::move(missing);
	return false;
}

// Mentre si è sul banco il circuito può cambiare da fuori (un file aperto, un esempio, annulla)
void CircuitLab::UI::LeaveBenchIfNeeded()
{
	if (m_labActive && !CircuitFitsBench())
		SetLabActive(false);
}

void CircuitLab::UI::DrawBenchRefusal()
{
	if (m_benchRefusal.empty())
		return;

	const char *title = "Laboratorio non disponibile";
	if (!ImGui::IsPopupOpen(title))
		ImGui::OpenPopup(title);
	const ImVec2 screen = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos({ screen.x / 2.0f, screen.y / 2.0f }, ImGuiCond_Appearing, { 0.5f, 0.5f });
	if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
		return;

	// I nomi sono quelli del menu Componenti, senza la scorciatoia
	std::string names;
	bool ground = false, source = false;
	for (const ComponentType type : m_benchRefusal)
	{
		const ComponentTypeInfo *info = FindComponentType(type);
		std::string name = info ? info->paletteLabel : "?";
		name = name.substr(0, name.rfind(" ("));
		names += (names.empty() ? "" : ", ") + name;
		ground = ground || type == ComponentType::ground;
	}
	for (const ComponentView &view : m_componentViewList)
		source = source || view.GetComponentType() == ComponentType::battery ||
			view.GetComponentType() == ComponentType::voltageGenerator;

	ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.0f);
	ImGui::TextUnformatted("Il laboratorio non prevede ancora tutti i componenti, quindi con questo circuito "
		"non si pu\xC3\xB2 passare al banco.");
	ImGui::Spacing();
	ImGui::TextUnformatted(("Sul banco mancano: " + names + ".").c_str());
	if (ground && source)
		ImGui::TextUnformatted("La massa si pu\xC3\xB2 togliere: con una pila o un generatore non serve.");
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
	if (ImGui::Button("Ho capito"))
	{
		m_benchRefusal.clear();
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}

// Il circuito con le posizioni sul banco. I componenti che non ne hanno ancora una (messi dallo
// schema) vengono disposti adesso, con i cavetti il meno possibile ingarbugliati.
CircuitLab::Lab::Snapshot CircuitLab::UI::LabSnapshot()
{
	Lab::Snapshot snapshot = m_onGetBenchSnapshot();

	std::vector<Lab::ArrangePart> parts;
	bool missing = false, placed = false;
	for (const ComponentView &view : m_componentViewList)
	{
		parts.push_back({ view.GetComponentLink(), view.GetComponentType(), view.GetPosition(), view.GetBenchPosition() });
		missing = missing || !view.GetBenchPosition();
		placed = placed || view.GetBenchPosition();
	}

	if (missing)
	{
		// In alto a sinistra può esserci la spiegazione dell'esempio aperto
		const float top = m_openExample ? BENCH_DESCRIPTION_HEIGHT : 20.0f;
		const Lab::ArrangeArea area{ { Lab::LabView::DRAWER_WIDTH + 20.0f, top },
			{ CanvasWidth() - 20.0f, CanvasHeight() - 40.0f } };
		const std::map<int, Vec2> positions = Lab::ArrangeBench(parts, snapshot.cables, area);

		Vec2 low(FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX);
		for (ComponentView &view : m_componentViewList)
		{
			const Vec2 position = positions.at(view.GetComponentLink());
			view.SetBenchPosition(position);
			const Vec2 half = Lab::ShapeOf(view.GetComponentType()).size * 0.5f;
			low = Vec2(std::min(low.x, position.x - half.x), std::min(low.y, position.y - half.y));
			high = Vec2(std::max(high.x, position.x + half.x), std::max(high.y, position.y + half.y + 20.0f));
		}

		// Un circuito tutto nuovo per il banco si inquadra intero
		if (!placed)
			m_lab->Fit(low, high, Vec2(CanvasWidth(), CanvasHeight()), top);
	}

	for (Lab::PartState &part : snapshot.parts)
		for (const ComponentView &view : m_componentViewList)
			if (view.GetComponentLink() == part.id)
				part.position = *view.GetBenchPosition();
	return snapshot;
}

void CircuitLab::UI::LabAddPart(ComponentType type, Vec2 benchPosition)
{
	const int id = m_onCircuitChange(type);

	// Il posto nello schema lo decide la disposizione automatica
	const ComponentTypeInfo *info = FindComponentType(type);
	AddViewComponent(id, info ? info->displayName : "Component", type, Vec2(), DEFAULT_ROTATION, false, benchPosition);
	ArrangeSchemaView();

	// Il generatore arriva con un segnale lento, che si vede: nello schema nasce a 0 V
	if (type == ComponentType::voltageGenerator)
		SetBenchWaveForm(id, WaveFormType::sineWaveForm);

	// L'interruttore arriva sul banco aperto, come lo si vede nel cassetto: è lo studente a chiuderlo
	if (type == ComponentType::switchComponent && m_onIsSwitchClosed(id))
		m_onToggleSwitch(id);
}

// Sul banco, togliendo un pezzo i suoi cavetti si staccano: chi era collegato attraverso di lui
// non resta unito (cancellando dallo schema, invece, i fili si richiudono)
void CircuitLab::UI::LabRemovePart(int compId)
{
	for (const Lab::Cable &cable : m_onGetBenchSnapshot().cables)
		if (cable.a.first == compId || cable.b.first == compId)
			m_onDisconnect(cable.a.first, cable.a.second, cable.b.first, cable.b.second);
	DeleteComponent(compId);
	ArrangeSchemaView();
}

// Dopo una modifica fatta sul banco lo schema si ridisegna da capo, ordinato e senza
// guardare dove stanno i pezzi sul banco
void CircuitLab::UI::ArrangeSchemaView()
{
	std::vector<std::pair<TerminalRef, TerminalRef>> cables;
	for (const Lab::Cable &cable : m_onGetBenchSnapshot().cables)
		cables.emplace_back(cable.a, cable.b);

	std::vector<SchemaPart> parts;
	for (ComponentView &view : m_componentViewList)
	{
		view.SetRotation(DEFAULT_ROTATION);
		view.SetMirrored(false);
		SchemaPart part{ view.GetComponentLink(), view.GetComponentType() };
		for (int i = 0; i < static_cast<int>(view.GetComponentDesign().terminalOffset.size()); i++)
			part.terminals.push_back(FromSf(GetRotatedTerminalPos(view, i)));
		parts.push_back(std::move(part));
	}

	const SchemaLayout layout = ArrangeSchema(parts, Lab::ConnectedGroups(cables));
	for (ComponentView &view : m_componentViewList)
	{
		const SchemaPlacement &place = layout.parts.at(view.GetComponentLink());
		view.SetPosition(place.position);
		view.SetRotation(place.rotation);
	}

	m_graph.Clear();
	for (const SchemaNet &net : layout.nets)
	{
		std::vector<int> ids;
		for (const SchemaPoint &point : net.points)
			ids.push_back(point.terminal.first == -1 ? m_graph.AddNodeView(-1, point.position)
				: m_graph.EnsureTerminalNodeView(point.terminal.first, point.terminal.second, point.position));
		for (const auto &[a, b] : net.wires)
			m_graph.AddBusEdge(ids[a], ids[b]);
	}
	CreateLinkViewCurrentList();
}
