// La parte di UI che lega lo schema al banco del laboratorio. Il circuito è uno solo: il banco
// ne mostra i componenti e i collegamenti (i cavetti) e li modifica; qui si tiene allineato il
// disegno dello schema, che ha in più le sue viste dei componenti e i suoi fili.
#include <algorithm>
#include <imgui.h>

#include "UI/UI.h"
#include "UI/lab/BenchGeometry.h"

namespace {
	// Il primo posto del banco utilizzabile: a sinistra c'è il cassetto
	const CircuitLab::Vec2 BENCH_MINIMUM(250.0f, 90.0f);
	// Nello schema, l'ingombro indicativo di un componente con la sua etichetta
	const CircuitLab::Vec2 SCHEMA_PART_SIZE(50.0f, 50.0f);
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
			SyncSchemaWires();
	};
	host.disconnect = [this](TerminalRef a, TerminalRef b)
	{
		m_onDisconnect(a.first, a.second, b.first, b.second);
		SyncSchemaWires();
	};
	host.toggleSwitch = [this](int compId) { m_onToggleSwitch(compId); };
	host.setValue = [this](int compId, ComponentValue key, double value)
	{
		std::map<ComponentValue, double> values = m_onGetComponentValues(compId);
		values[key] = value;
		m_onSetComponentValues(compId, values);
	};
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
		for (const auto &[terminal, current] : m_simulationOutput.terminalCurrent)
			if (terminal.second == 0)
				power.current[terminal.first] = current;
		return power;
	};
	m_lab = std::make_unique<Lab::LabView>(m_font, std::move(host));
}

void CircuitLab::UI::SetLabActive(bool active)
{
	if (active == m_labActive)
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
	CreateLinkViewCurrentList();
}

// Il circuito con le posizioni sul banco. Un componente che non ne ha ancora una (messo dallo
// schema) la riceve adesso, ricalcando la disposizione dello schema.
CircuitLab::Lab::Snapshot CircuitLab::UI::LabSnapshot()
{
	Lab::Snapshot snapshot = m_onGetBenchSnapshot();

	std::vector<Lab::Occupied> occupied;
	for (const ComponentView &view : m_componentViewList)
		if (view.GetBenchPosition())
			occupied.push_back({ *view.GetBenchPosition(), Lab::ShapeOf(view.GetComponentType()).size });

	for (ComponentView &view : m_componentViewList)
		if (!view.GetBenchPosition())
		{
			const Vec2 size = Lab::ShapeOf(view.GetComponentType()).size;
			const Vec2 position = Lab::FindFreeSpot(Lab::SchemaToBench(view.GetPosition()), size, occupied, BENCH_MINIMUM);
			view.SetBenchPosition(position);
			occupied.push_back({ position, size });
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

	// Nello schema va nel punto corrispondente, o nel primo libero lì accanto
	std::vector<Lab::Occupied> occupied;
	for (const ComponentView &view : m_componentViewList)
		occupied.push_back({ view.GetPosition(), SCHEMA_PART_SIZE });
	const Vec2 position = Lab::FindFreeSpot(Lab::BenchToSchema(benchPosition), SCHEMA_PART_SIZE, occupied, Vec2(40.0f, 40.0f));

	const ComponentTypeInfo *info = FindComponentType(type);
	AddViewComponent(id, info ? info->displayName : "Component", type, position, DEFAULT_ROTATION, false, benchPosition);
	SnapComponentToGrid(m_componentViewList.back());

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
	SyncSchemaWires();
	DeleteComponent(compId);
	CreateLinkViewCurrentList();
}

void CircuitLab::UI::SyncSchemaWires()
{
	std::vector<std::pair<TerminalRef, TerminalRef>> cables;
	for (const Lab::Cable &cable : m_onGetBenchSnapshot().cables)
		cables.emplace_back(cable.a, cable.b);

	m_graph.MatchGroups(Lab::ConnectedGroups(cables), [this](const TerminalRef &terminal)
		{
			const std::vector<sf::Vector2f> positions = GetTerminalPositionbyCompId(terminal.first);
			return terminal.second < static_cast<int>(positions.size()) ? FromSf(positions[terminal.second]) : Vec2();
		});
	CreateLinkViewCurrentList();
}
