#include <algorithm>
#include <cassert>
#include <iostream>
#include <numeric>
#include <set>
#include <utility>

#include "Core/Circuit.h"
#include "Common/Logger.h"

// Scandisce tutti i terminali di tutti i componenti per raccogliere i nodi attivi
// (esclude il nodo ground, nodeId == 0, e i terminali mai collegati, nodeId == -1),
// costruisce la mappa nodeId -> indice matrice, e assegna le righe extra per le
// sorgenti di tensione.
// Restituisce la dimensione totale della matrice MNA.
int CircuitLab::Circuit::ComputeNodes()
{
	std::set<int> nodes;
	for (const auto &comp : m_components) {
		const std::vector<Terminal> &terminals = comp->GetTerminals();
		for (const auto &terminal : terminals) {
			// Il nodo 0 è il ground e -1 è "mai collegato": nessuno dei due
			// occupa una riga nella matrice MNA. Con "!= 0" invece di "> 0",
			// tutti i terminali scollegati (nodeId == -1, il valore di default)
			// venivano trattati come se fossero un unico nodo reale condiviso,
			// corrompendo la soluzione.
			if (terminal.GetNodeId() > 0)
				nodes.insert(terminal.GetNodeId());
		}
	}

	// Mappa ogni nodeId a un indice progressivo (0, 1, 2, ...)
	int i = 0;
	for (const auto &node : nodes) {
		m_nodesMap[node] = i;
		i++;
	}

	// LOG: una sola riga (la matrice si ricostruisce ad ogni modifica di un valore, anche mentre si
	// trascina uno slider: una riga per nodo, con il flush su file e console, pesava sul frame)
	std::ostringstream nodeList;
	for (const auto &n : nodes)
		nodeList << ' ' << n;
	LOG_DEBUG("nodes in set:" << nodeList.str());

	// Le sorgenti di tensione introducono una variabile extra (la corrente)
	// che occupa una riga/colonna aggiuntiva in fondo alla matrice
	int k = static_cast<int>(nodes.size());
	for (const auto &comp : m_components) {
		if (comp->GetExtraVariables()) {
			m_voltageSourceMap[comp->GetId()] = k++;
		}
	}

	const int size = static_cast<int>(nodes.size() + m_voltageSourceMap.size());
	m_indexToNode.assign(size, -1);
	m_indexToSource.assign(size, -1);
	for (const auto &[nodeId, index] : m_nodesMap)
		m_indexToNode[index] = nodeId;
	for (const auto &[componentId, index] : m_voltageSourceMap)
		m_indexToSource[index] = componentId;

	return size;
}

void CircuitLab::Circuit::ComputeMatrix()
{
	if (!m_isDirty)
		return;

	// Le mappe vanno azzerate prima di ogni ricalcolo per evitare dati obsoleti
	m_nodesMap.clear();
	m_voltageSourceMap.clear();

	if (m_benchMode)
		AssignNodesToFreeTerminals();

	int num_nodes = ComputeNodes();
	m_circuitMatrix = Eigen::MatrixXd::Zero(num_nodes, num_nodes);
	m_circuitVector = Eigen::VectorXd::Zero(num_nodes);

	const double stampStep = m_dcAnalysis ? DC_ANALYSIS_STEP : m_h;
	for (const auto &comp : m_components)
		comp->StampMatrix(m_circuitMatrix, m_nodesMap, m_voltageSourceMap, stampStep);

	// Punto di lavoro DC: un piccolo shunt a massa su ogni nodo (come il "gmin" di SPICE).
	// Un nodo collegato solo a condensatori (aperti in DC) non avrebbe altrimenti nessun
	// riferimento e la matrice sarebbe singolare; 1e-12 S non altera i valori di un circuito
	// reale (corrisponde a una resistenza di 1 TOhm).
	if (m_dcAnalysis)
		for (size_t i = 0; i < m_nodesMap.size(); i++)
			m_circuitMatrix(i, i) += DC_NODE_SHUNT_CONDUCTANCE;

	if (m_benchMode || NeedsBatteryReference())
		StampBenchReferences();

	if (m_onFactorize)
		m_onFactorize(m_circuitMatrix);
	m_isDirty = false;
}

void CircuitLab::Circuit::ComputeVector(const StampContext &ctx)
{
	assert(!m_isDirty && "ComputeVector called before ComputeMatrix");
	m_circuitVector.setZero(m_circuitMatrix.rows());

	StampContext stampCtx = ctx;
	if (m_dcAnalysis)
		stampCtx.h = DC_ANALYSIS_STEP;

	for (const auto &comp : m_components)
		comp->StampVector(m_circuitVector, m_nodesMap, m_voltageSourceMap, stampCtx);
}

void CircuitLab::Circuit::ApplyDcState(const Eigen::VectorXd &x)
{
	for (const auto &comp : m_components)
	{
		std::vector<double> voltages;
		for (const Terminal &terminal : comp->GetTerminals())
		{
			// massa (0) e terminali liberi (-1) non hanno riga in matrice: tensione 0
			const int nodeId = terminal.GetNodeId();
			voltages.push_back(nodeId > 0 ? x[m_nodesMap.at(nodeId)] : 0.0);
		}
		comp->SetStateFromDc(voltages);
	}
}

bool CircuitLab::Circuit::HasNonlinearComponents() const
{
	for (const auto &comp : m_components)
		if (comp->IsNonlinear())
			return true;
	return false;
}

bool CircuitLab::Circuit::StampNonlinear(Eigen::MatrixXd &A, Eigen::VectorXd &B, const Eigen::VectorXd &x) const
{
	bool anyLimited = false;
	for (const auto &comp : m_components)
		if (comp->IsNonlinear())
			anyLimited |= comp->StampNonlinear(A, B, m_nodesMap, x);
	return anyLimited;
}

bool CircuitLab::Circuit::NonlinearConverged(const Eigen::VectorXd &x) const
{
	for (const auto &comp : m_components)
		if (comp->IsNonlinear() && !comp->HasConverged(m_nodesMap, x))
			return false;
	return true;
}


// Restituisce un puntatore costante al componente con l'ID dato (nullptr se non trovato)
const CircuitLab::Component *CircuitLab::Circuit::GetComponentById(int compId) const
{
	for (auto const &c : m_components)
		if (c->GetId() == compId)
			return c.get();
	return nullptr;
}

// Versione non-const: usata quando è necessario modificare il componente trovato
CircuitLab::Component *CircuitLab::Circuit::GetComponentById(int compId)
{
	return const_cast<Component *>(std::as_const(*this).GetComponentById(compId));
}

void CircuitLab::Circuit::RenameNode(int from, int to)
{
	if (from <= 0 || from == to)
		return;
	for (const auto &comp : m_components)
		for (int i = 0; i < static_cast<int>(comp->GetTerminals().size()); i++)
			if (comp->GetTerminal(i).GetNodeId() == from)
				comp->GetTerminal(i).SetNodeId(to);
}

bool CircuitLab::Circuit::IsDuplicate(Link newLink) const
{
	bool duplicate = std::any_of(m_links.begin(), m_links.end(), [&](const Link &l) {
		return (l.compId1 == newLink.compId1 && l.termIndex1 == newLink.termIndex1 && l.compId2 == newLink.compId2 && l.termIndex2 == newLink.termIndex2) ||
			(l.compId1 == newLink.compId2 && l.termIndex1 == newLink.termIndex2 && l.compId2 == newLink.compId1 && l.termIndex2 == newLink.termIndex1);
		});
	return duplicate;
}


double CircuitLab::Circuit::GetMaxFrequency() const
{
	double maxFrequency = 0.0;
	for (auto const &comp : m_components)
	{
		if (comp->GetType() == ComponentType::voltageGenerator &&
			comp->GetWaveFormType() != WaveFormType::none &&
			comp->GetWaveFormType() != WaveFormType::dcWaveForm)
		{
			auto value = comp->GetValues();
			double freq = value.at(ComponentValue::frequency);
			if (freq > maxFrequency)
				maxFrequency = freq;
		}
	}
	return maxFrequency;
}


void CircuitLab::Circuit::Clear()
{
	m_nextNodeId = 1;
	m_isDirty = true;
	m_components.clear();
	m_links.clear();
	m_nextComponentId = 1;
}

void CircuitLab::Circuit::ResetDynamicState()
{
	for (auto &comp : m_components)
		comp->ResetDynamicState();
	m_isDirty = true; // la matrice cachata può dipendere dallo stato appena azzerato (StampMatrix)
}

// Restituisce la lista dei nodeId dei terminali del componente con l'ID dato
std::vector<int> CircuitLab::Circuit::GetNodesIdFromComponentId(int compId) const
{
	for (const auto &comp : m_components)
		if (comp->GetId() == compId)
			return comp->GetTerminalNodeIds();
	return std::vector<int>();
}

// Ricerca inversa nella mappa nodi: dato un indice nella matrice, restituisce il nodeId (-1 se non trovato)
int CircuitLab::Circuit::GetNodesFromIndex(int index) const
{
	if (index < 0 || index >= static_cast<int>(m_indexToNode.size()))
		return -1;
	return m_indexToNode[index];
}

int CircuitLab::Circuit::GetIndexFromNodes(int nodeId) const
{
	return m_nodesMap.at(nodeId);
}

bool CircuitLab::Circuit::TryGetIndexFromNodes(int nodeId, int &index) const
{
	const auto it = m_nodesMap.find(nodeId);
	if (it == m_nodesMap.end())
		return false;
	index = it->second;
	return true;
}

// Ricerca inversa nella mappa sorgenti: dato un indice nella matrice, restituisce il componentId (-1 se non trovato)
int CircuitLab::Circuit::GetCurrentFromIndex(int index) const
{
	if (index < 0 || index >= static_cast<int>(m_indexToSource.size()))
		return -1;
	return m_indexToSource[index];
}

std::map<CircuitLab::ComponentValue, double> CircuitLab::Circuit::GetComponentValues(int compId) const
{
	return GetComponentById(compId)->GetValues();
}

void CircuitLab::Circuit::SetComponentValues(int compId, const std::map<CircuitLab::ComponentValue, double> &values)
{
	GetComponentById(compId)->SetValues(values);
	InvalidateCircuit();
}

void CircuitLab::Circuit::ToggleSwitch(int compId)
{
	GetComponentById(compId)->ToggleSwitch();
	InvalidateCircuit();
}


CircuitLab::ComponentType CircuitLab::Circuit::GetComponentType(int compId) const
{
	for (const auto &comp : m_components)
		if (comp->GetId() == compId)
			return comp->GetType();

	return ComponentType::node;
}

bool CircuitLab::Circuit::CircuitHasOnlyGround() const
{
	for (auto const &comp : m_components)
		if (!comp->IsGround())
			return false;

	return true;
}

bool CircuitLab::Circuit::HasFloatingTerminal() const
{
	// Conta quanti terminali condividono ciascun nodeId "reale" (>= 0).
	std::map<int, int> nodeTerminalCount;

	for (auto const &comp : m_components)
	{
		for (auto const &terminal : comp->GetTerminals())
		{
			int nodeId = terminal.GetNodeId();
			// -1 è il valore condiviso da OGNI terminale mai collegato: non indica
			// un nodo reale, quindi va controllato a parte (non nella mappa sopra,
			// altrimenti terminali scollegati e non correlati sembrerebbero "collegati
			// tra loro" solo perché condividono lo stesso segnaposto).
			if (nodeId == -1)
				return true;
			nodeTerminalCount[nodeId]++;
		}
	}

	// Un nodo con un solo terminale è un ramo aperto: elettricamente equivale
	// a un terminale mai collegato (nessun percorso di ritorno per la corrente),
	// anche se qui ha un nodeId "vero" invece di -1 (es. l'altro capo di un
	// componente rimasto orfano dopo aver cancellato ciò a cui era collegato).
	for (auto const &[nodeId, count] : nodeTerminalCount)
		if (count < 2)
			return true;

	return false;
}

// Collega due terminali tra loro, unificando i nodeId.
// Il nodo risultante è, in ordine di precedenza:
//   1. la massa (0), se uno dei due terminali è a massa;
//   2. il nodo già assegnato a uno dei due (il primo, se entrambi ne hanno uno);
//   3. un nodo nuovo, se entrambi sono liberi (-1).
// Il vecchio nodo di ciascun terminale (se reale) viene rinumerato in blocco, così tutti i
// terminali già collegati a lui seguono il collegamento.
bool CircuitLab::Circuit::ConnectTerminals(int comp1Id, int termComp1, int comp2Id, int termComp2, bool addLink)
{
	if (comp1Id == comp2Id) return false;

	Component *comp1 = GetComponentById(comp1Id);
	Component *comp2 = GetComponentById(comp2Id);
	if (!comp1 || !comp2) return false;

	InvalidateCircuit();

	if (addLink)
		if (!IsDuplicate(Link{ comp1Id, termComp1, comp2Id, termComp2 }))
			m_links.emplace_back(Link{ comp1Id, termComp1, comp2Id, termComp2 });

	Terminal &terminal1 = comp1->GetTerminal(termComp1);
	Terminal &terminal2 = comp2->GetTerminal(termComp2);
	const int id1 = terminal1.GetNodeId();
	const int id2 = terminal2.GetNodeId();

	int nodeId;
	if (id1 == 0 || id2 == 0)
		nodeId = 0;
	else if (id1 > 0)
		nodeId = id1;
	else if (id2 > 0)
		nodeId = id2;
	else
		nodeId = m_nextNodeId++;

	RenameNode(id1, nodeId);
	RenameNode(id2, nodeId);
	terminal1.SetNodeId(nodeId);
	terminal2.SetNodeId(nodeId);

	LOG_DEBUG("Link tra comp" << comp1Id << " term" << termComp1 << " (" << nodeId <<
		") -> comp" << comp2Id << " term" << termComp2 << " (" << nodeId << ")");
	return true;
}

CircuitLab::Circuit::Circuit() : m_nextNodeId(1), m_isDirty(true), m_h(0.001)
{}

// GetCircuitMatrix usa lazy evaluation: delega a ComputeMatrix() che agisce solo se dirty.
// Il vettore, invece, va ricalcolato ad ogni step con ComputeVector()
const Eigen::MatrixXd &CircuitLab::Circuit::GetCircuitMatrix()
{
	ComputeMatrix();
	return m_circuitMatrix;
}

const Eigen::VectorXd &CircuitLab::Circuit::GetCircuitVector()
{
	return m_circuitVector;
}

int CircuitLab::Circuit::AddComponent(std::unique_ptr<Component> comp)
{
	const int id = m_nextComponentId++;
	comp->m_id = id;
	m_components.emplace_back(std::move(comp));
	InvalidateCircuit();
	return id;
}

void CircuitLab::Circuit::FreeTerminal(int compId, int termIndex)
{
	Component *comp = GetComponentById(compId);
	if (!comp || termIndex < 0 || termIndex >= static_cast<int>(comp->GetTerminals().size()))
		return;

	comp->GetTerminal(termIndex).SetNodeId(-1);

	m_links.erase(
		std::remove_if(m_links.begin(), m_links.end(),
			[compId, termIndex](const Link &l) {
				return (l.compId1 == compId && l.termIndex1 == termIndex) ||
					(l.compId2 == compId && l.termIndex2 == termIndex);
			}),
		m_links.end()
	);

	InvalidateCircuit();
}

void CircuitLab::Circuit::DetachFromGround(const std::vector<std::pair<int, int>> &terminals)
{
	std::vector<Terminal *> grounded;
	for (const auto &[compId, termIndex] : terminals)
	{
		Component *comp = GetComponentById(compId);
		if (!comp || termIndex < 0 || termIndex >= static_cast<int>(comp->GetTerminals().size()))
			continue;
		if (comp->GetTerminals()[termIndex].GetNodeId() == 0)
			grounded.push_back(&comp->GetTerminal(termIndex));
	}
	if (grounded.empty())
		return;

	// Un terminale solo non ha più nessuno con cui condividere il nodo; due o più
	// restano uniti su un nodo nuovo (che una massa ricollegata poi riporterà a 0).
	const int newNodeId = (grounded.size() == 1) ? -1 : m_nextNodeId++;
	for (Terminal *terminal : grounded)
		terminal->SetNodeId(newNodeId);

	InvalidateCircuit();
}

bool CircuitLab::Circuit::DisconnectTerminals(int comp1Id, int termComp1, int comp2Id, int termComp2)
{
	const auto link = std::find_if(m_links.begin(), m_links.end(), [&](const Link &l) {
		return (l.compId1 == comp1Id && l.termIndex1 == termComp1 && l.compId2 == comp2Id && l.termIndex2 == termComp2) ||
			(l.compId1 == comp2Id && l.termIndex1 == termComp2 && l.compId2 == comp1Id && l.termIndex2 == termComp1);
		});
	if (link == m_links.end())
		return false;

	m_links.erase(link);
	RebuildNodes();
	return true;
}

void CircuitLab::Circuit::RegroupTerminals(const std::vector<std::vector<std::pair<int, int>>> &groups)
{
	std::set<std::pair<int, int>> touched;
	for (const auto &group : groups)
		touched.insert(group.begin(), group.end());

	m_links.erase(
		std::remove_if(m_links.begin(), m_links.end(),
			[&touched](const Link &l) {
				return touched.count({ l.compId1, l.termIndex1 }) || touched.count({ l.compId2, l.termIndex2 });
			}),
		m_links.end()
	);

	for (const auto &group : groups)
		for (size_t i = 1; i < group.size(); i++)
		{
			// Due terminali dello stesso componente non si collegano direttamente: ciascuno si lega
			// al primo del gruppo che appartiene a un altro componente
			const auto other = std::find_if(group.begin(), group.end(),
				[&](const std::pair<int, int> &t) { return t.first != group[i].first; });
			if (other == group.end())
				continue;

			const Link link{ other->first, other->second, group[i].first, group[i].second };
			if (!IsDuplicate(link))
				m_links.emplace_back(link);
		}

	RebuildNodes();
}

void CircuitLab::Circuit::RebuildNodes()
{
	// Si azzera tutto (la massa resta massa) ricordando il nodo di prima di ogni terminale
	std::vector<std::pair<Terminal *, int>> previous;
	for (const auto &comp : m_components)
		for (int i = 0; i < static_cast<int>(comp->GetTerminals().size()); i++)
		{
			Terminal &terminal = comp->GetTerminal(i);
			previous.emplace_back(&terminal, terminal.GetNodeId());
			terminal.SetNodeId(comp->IsGround() ? 0 : -1);
		}

	const int firstNewId = m_nextNodeId;
	for (const Link &link : m_links)
		ConnectTerminals(link.compId1, link.termIndex1, link.compId2, link.termIndex2, false);

	// Ogni nodo nuovo riprende il numero che aveva uno dei suoi terminali, se non è già stato preso
	// (un nodo diviso in due: un pezzo lo conserva, l'altro ne ha uno nuovo)
	std::set<int> claimed;
	for (const auto &[terminal, oldId] : previous)
	{
		const int newId = terminal->GetNodeId();
		if (newId >= firstNewId && oldId > 0 && claimed.insert(oldId).second)
			RenameNode(newId, oldId);
	}

	InvalidateCircuit();
}

void CircuitLab::Circuit::SetBenchMode(bool on)
{
	if (on == m_benchMode)
		return;

	m_benchMode = on;
	if (!on)
		RebuildNodes(); // i terminali liberi tornano senza nodo (-1)
	InvalidateCircuit();
}

void CircuitLab::Circuit::AssignNodesToFreeTerminals()
{
	for (const auto &comp : m_components)
		for (int i = 0; i < static_cast<int>(comp->GetTerminals().size()); i++)
			if (comp->GetTerminal(i).GetNodeId() == -1)
				comp->GetTerminal(i).SetNodeId(m_nextNodeId++);
}

bool CircuitLab::Circuit::NeedsBatteryReference() const
{
	bool source = false;
	for (const auto &comp : m_components)
	{
		if (comp->IsGround())
			return false;
		source = source || comp->GetType() == ComponentType::battery || comp->GetType() == ComponentType::voltageGenerator;
	}
	return source;
}

// Cerca le parti del circuito non collegate tra loro (union-find sulle righe della matrice,
// con la massa come riga in più) e ancora a 0 V un punto di quelle che non toccano la massa:
// senza, le loro tensioni sarebbero indeterminate e la matrice singolare.
void CircuitLab::Circuit::StampBenchReferences()
{
	const int ground = static_cast<int>(m_nodesMap.size());
	auto indexOf = [this, ground](const Terminal &t) { return t.GetNodeId() > 0 ? m_nodesMap.at(t.GetNodeId()) : ground; };
	for (const int reference : ChooseReferences(indexOf, ground))
		m_circuitMatrix(reference, reference) += BENCH_REFERENCE_CONDUCTANCE;
}

std::vector<int> CircuitLab::Circuit::ChooseReferences(const std::function<int(const Terminal &)> &indexOf, int ground,
	std::vector<std::pair<int, int>> *source) const
{
	std::vector<int> parent(ground + 1);
	std::iota(parent.begin(), parent.end(), 0);

	auto root = [&parent](int i)
	{
		while (parent[i] != i)
			i = parent[i] = parent[parent[i]];
		return i;
	};

	// Un componente unisce i suoi terminali, tranne quelli isolati tra loro (trasformatore)
	for (const auto &comp : m_components)
	{
		const std::vector<Terminal> &terminals = comp->GetTerminals();
		for (int i = 1; i < static_cast<int>(terminals.size()); i++)
			for (int j = 0; j < i; j++)
				if (comp->IsolationGroup(i) == comp->IsolationGroup(j))
					parent[root(indexOf(terminals[i]))] = root(indexOf(terminals[j]));
	}

	// Come riferimento si preferisce il polo negativo di un generatore
	std::vector<int> reference(ground + 1, -1);
	std::vector<std::pair<int, int>> chosen(ground + 1, { -1, -1 });
	for (const auto &comp : m_components)
		if (comp->GetType() == ComponentType::voltageGenerator || comp->GetType() == ComponentType::battery)
		{
			const int negative = indexOf(comp->GetTerminals()[1]);
			if (negative != ground && reference[root(negative)] == -1)
			{
				reference[root(negative)] = negative;
				chosen[root(negative)] = { comp->GetId(), 1 };
			}
		}

	const int groundRoot = root(ground);
	for (int i = 0; i < ground; i++)
	{
		const int r = root(i);
		if (r != groundRoot && reference[r] == -1)
			reference[r] = i;
	}

	std::vector<int> result;
	for (int r = 0; r <= ground; r++)
		if (r != groundRoot && root(r) == r && reference[r] != -1)
		{
			result.push_back(reference[r]);
			if (source && chosen[r].first != -1)
				source->push_back(chosen[r]);
		}
	return result;
}

std::vector<std::pair<int, int>> CircuitLab::Circuit::GetBatteryReferences() const
{
	std::vector<std::pair<int, int>> references;
	if (!NeedsBatteryReference())
		return references;

	// Gli indici dei nodi usati ora: fuori dalla modalità banco un terminale libero non ne ha
	std::map<int, int> index;
	for (const auto &comp : m_components)
		for (const Terminal &terminal : comp->GetTerminals())
			if (terminal.GetNodeId() > 0)
				index.emplace(terminal.GetNodeId(), static_cast<int>(index.size()));
	const int ground = static_cast<int>(index.size());
	auto indexOf = [&index, ground](const Terminal &t) { return t.GetNodeId() > 0 ? index.at(t.GetNodeId()) : ground; };

	ChooseReferences(indexOf, ground, &references);
	return references;
}

// Rimuove un componente dal circuito insieme a tutti i link che lo coinvolgono.
// I nodeId dei terminali rimasti NON vengono toccati: nessun componente di questo
// simulatore può collegare i propri due terminali tra loro (ConnectTerminals lo
// impedisce), quindi cancellare un componente non può mai richiedere di "separare"
// un nodo che due terminali di ALTRI componenti condividono — quella condivisione
// esiste indipendentemente da lui. Ricostruire tutto da zero rieseguendo solo i
// link sopravvissuti era sbagliato: se un nodo era formato da più link in serie che
// passavano per il terminale del componente eliminato (es. una giunzione a 3 fili),
// si perdeva anche il collegamento tra gli altri due, anche se elettricamente
// restavano sullo stesso nodo.
void CircuitLab::Circuit::RemoveComponent(int compId)
{
	Component *removed = GetComponentById(compId);
	if (!removed) return;

	// I nodeId dei terminali rimasti restano com'erano, ma m_links è ciò che si
	// salva su file (e che undo/redo e Load rieseguono per ricostruire i nodi):
	// se due terminali erano uniti SOLO perché entrambi collegati a un terminale
	// del componente eliminato (es. A-X e X-B, con X che sparisce), togliendo i
	// link di X resterebbero nel circuito vivo sullo stesso nodo ma non più nel
	// file, e al ricaricamento sarebbero scollegati. Per ogni terminale di X si
	// uniscono quindi direttamente fra loro quelli a cui era collegato.
	const int removedTerminals = static_cast<int>(removed->GetTerminals().size());
	for (int t = 0; t < removedTerminals; t++)
	{
		std::vector<std::pair<int, int>> neighbors;
		for (const Link &l : m_links)
		{
			if (l.compId1 == compId && l.termIndex1 == t)
				neighbors.emplace_back(l.compId2, l.termIndex2);
			else if (l.compId2 == compId && l.termIndex2 == t)
				neighbors.emplace_back(l.compId1, l.termIndex1);
		}
		for (size_t i = 1; i < neighbors.size(); i++)
		{
			Link keep{ neighbors[0].first, neighbors[0].second, neighbors[i].first, neighbors[i].second };
			if (keep.compId1 != keep.compId2 && !IsDuplicate(keep))
				m_links.emplace_back(keep);
		}
	}

	// Rimuove il componente dalla lista
	m_components.erase(
		std::remove_if(m_components.begin(), m_components.end(),
			[compId](const std::unique_ptr<Component> &c) {
				return c->GetId() == compId;
			}),
		m_components.end()
	);

	// Rimuove tutti i link che coinvolgevano il componente eliminato
	m_links.erase(
		std::remove_if(m_links.begin(), m_links.end(),
			[compId](const Link &l) {
				return (l.compId1 == compId || l.compId2 == compId);
			}),
		m_links.end()
	);

	// Un terminale rimasto SOLO sul suo nodo non è più collegato a nulla: lo si
	// riporta a "libero" (-1). Vale sia per un nodo reale (>0) rimasto con un
	// terminale, sia per la massa (0) quando è stato eliminato l'ultimo componente
	// Ground. Senza questo il terminale conserverebbe il vecchio numero di nodo
	// (o resterebbe collegato a massa) senza alcun filo che lo mostri, e
	// l'interfaccia, che ora toglie il filo insieme al componente, direbbe una
	// cosa diversa dal circuito. Gli altri terminali dei nodi condivisi restano.
	std::map<int, int> terminalsPerNode;
	bool groundLeft = false;
	for (const auto &comp : m_components)
	{
		if (comp->IsGround())
			groundLeft = true;
		for (const auto &term : comp->GetTerminals())
			if (term.GetNodeId() > 0)
				terminalsPerNode[term.GetNodeId()]++;
	}
	for (const auto &comp : m_components)
		for (int i = 0; i < static_cast<int>(comp->GetTerminals().size()); i++)
		{
			const int nodeId = comp->GetTerminals()[i].GetNodeId();
			if ((nodeId > 0 && terminalsPerNode[nodeId] == 1) || (nodeId == 0 && !groundLeft))
				comp->GetTerminal(i).SetNodeId(-1);
		}

	InvalidateCircuit();
}