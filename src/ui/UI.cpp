#include <imgui-SFML.h>
#include <imgui.h>
#include <implot.h>
#include <array>
#include <numbers>
#include <set>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "UI/UI.h"
#include "Components/Multimeter.h"
#include "UI/FileDialog.h"
#include <filesystem>
#include "Core/Vector2.h"
#include "Common/Logger.h"
#include "Common/SimulationSettings.h"

namespace {
	// Nome e cartella di un percorso in UTF-8 (come arrivano dalla finestra di scelta file)
	std::filesystem::path PathFromUtf8(const std::string &utf8)
	{
		return std::filesystem::path(reinterpret_cast<const char8_t *>(utf8.c_str()));
	}

	std::string Utf8Of(const std::filesystem::path &path)
	{
		const std::u8string u8 = path.u8string();
		return std::string(reinterpret_cast<const char *>(u8.c_str()), u8.size());
	}

	std::string FileNameOf(const std::string &path) { return Utf8Of(PathFromUtf8(path).filename()); }
	std::string DirectoryOf(const std::string &path) { return Utf8Of(PathFromUtf8(path).parent_path()); }

	// Vero per i componenti il cui stato si cambia con click/tasto invece che
	// editando un valore numerico (Switch: aperto/chiuso; deviatore: via 1/via 2).
	// Entrambi implementano Component::ToggleSwitch/IsSwitchClosed, riusati identici.
	bool IsToggleableByClick(CircuitLab::ComponentType type)
	{
		const CircuitLab::ComponentTypeInfo *info = CircuitLab::FindComponentType(type);
		return info && info->toggleableByClick;
	}

	// Nome interno di un tipo di componente (salvato come "name" in ComponentView,
	// vedi UI::PlaceNewComponent); non è mostrato in UI (il canvas usa solo
	// ComponentPrefix+id), quindi conta solo per coerenza tra le istanze.
	const char *ComponentDisplayName(CircuitLab::ComponentType type)
	{
		const CircuitLab::ComponentTypeInfo *info = CircuitLab::FindComponentType(type);
		return info ? info->displayName : "Component";
	}

	// Una voce della palette componenti, mostrata nel menu Componenti (vedi
	// UI::DrawMainMenuBar): l'etichetta include la scorciatoia da tastiera,
	// così l'utente non deve più memorizzarle a parte. Le categorie e le voci
	// escono dalla tabella CircuitLab::COMPONENT_TYPES, nel suo ordine.
	struct PaletteEntry { CircuitLab::ComponentType type; const char *label; };
	struct PaletteCategory { const char *name; std::vector<PaletteEntry> entries; };

	const std::vector<PaletteCategory> &ComponentPalette()
	{
		static const std::vector<PaletteCategory> palette = []
		{
			std::vector<PaletteCategory> categories;
			for (const CircuitLab::ComponentTypeInfo &info : CircuitLab::COMPONENT_TYPES)
			{
				auto it = std::find_if(categories.begin(), categories.end(),
					[&](const PaletteCategory &c) { return std::string_view(c.name) == info.category; });
				if (it == categories.end())
					it = categories.insert(categories.end(), PaletteCategory{ info.category, {} });
				it->entries.push_back({ info.type, info.paletteLabel });
			}
			return categories;
		}();
		return palette;
	}

	// Unità di misura di una proprietà di componente ("" se adimensionale o non
	// univoca, es. la fase, per cui non si mostra alcuna forma con prefisso SI).
	const char *ComponentValueUnit(CircuitLab::ComponentValue value)
	{
		switch (value)
		{
		case CircuitLab::ComponentValue::resistance:        return "Ohm";
		case CircuitLab::ComponentValue::voltage:           return "V";
		case CircuitLab::ComponentValue::amplitude:         return "V";
		case CircuitLab::ComponentValue::frequency:         return "Hz";
		case CircuitLab::ComponentValue::capacitance:       return "F";
		case CircuitLab::ComponentValue::inductance:        return "H";
		case CircuitLab::ComponentValue::saturationCurrent: return "A";
		case CircuitLab::ComponentValue::primaryInductance:   return "H";
		case CircuitLab::ComponentValue::secondaryInductance: return "H";
		case CircuitLab::ComponentValue::thresholdVoltage:  return "V";
		case CircuitLab::ComponentValue::internalResistance: return "Ohm";
		case CircuitLab::ComponentValue::nominalVoltage:    return "V";
		case CircuitLab::ComponentValue::nominalPower:      return "W";
		default:                                            return "";
		}
	}

	// Formatta un valore con prefisso SI ("8.05 V", "250 uV", "4.3 mA"). Il micro
	// è scritto "u": il font predefinito di ImGui non ha il glifo "µ", e il resto
	// dell'interfaccia (es. il combo del timestep) usa già "us".
	std::string FormatEngineering(double value, const char *unit)
	{
		struct Prefix { double scale; const char *name; };
		static const Prefix prefixes[] = {
			{ 1e9, "G" }, { 1e6, "M" }, { 1e3, "k" }, { 1.0, "" },
			{ 1e-3, "m" }, { 1e-6, "u" }, { 1e-9, "n" }, { 1e-12, "p" },
		};

		const double magnitude = std::abs(value);
		// Sotto 0.1 pV/pA è solo rumore di arrotondamento (es. la media di una
		// sinusoide simmetrica): meglio "0" che "0.08 pV".
		if (magnitude < 1e-13)
			return std::string("0 ") + unit;

		const Prefix *chosen = &prefixes[std::size(prefixes) - 1];
		for (const Prefix &p : prefixes)
			if (magnitude >= p.scale)
			{
				chosen = &p;
				break;
			}

		char buffer[48];
		std::snprintf(buffer, sizeof(buffer), "%.4g %s%s", value / chosen->scale, chosen->name, unit);
		return buffer;
	}

	// Notazione scientifica con mantissa in [1,10) e senza zeri inutili: "2.5e-3",
	// "1e1", "0". L'esponente c'è sempre (anche "5e0") per restare uniforme lungo un asse.
	std::string FormatScientific(double value)
	{
		if (std::abs(value) < 1e-300)
			return "0";

		int exponent = static_cast<int>(std::floor(std::log10(std::abs(value))));
		double mantissa = value / std::pow(10.0, exponent);

		char buffer[32];
		std::snprintf(buffer, sizeof(buffer), "%.4g", mantissa);
		// L'arrotondamento a 4 cifre può dare 10 (es. 9.99996): rinormalizza
		if (std::abs(std::atof(buffer)) >= 10.0)
		{
			exponent++;
			std::snprintf(buffer, sizeof(buffer), "%.4g", mantissa / 10.0);
		}

		return std::string(buffer) + "e" + std::to_string(exponent);
	}

	// Contesto per il formattatore degli assi di ImPlot: quale notazione e, per la
	// notazione SI, quale unità ("s" per il tempo, "V"/"A" per l'asse Y, "" se mista).
	struct AxisNotation {
		int notation; // OSC_NOTATION_* di UI (1 = scientifica, 2 = SI)
		const char *unit;
	};

	int FormatAxisTick(double value, char *buffer, int size, void *userData)
	{
		const AxisNotation *axis = static_cast<const AxisNotation *>(userData);

		std::string text = (axis->notation == 1) ? FormatScientific(value) : FormatEngineering(value, axis->unit);
		while (!text.empty() && text.back() == ' ')
			text.pop_back();

		return std::snprintf(buffer, size, "%s", text.c_str());
	}

	// Misure di un canale sulla porzione di campioni visibile nel grafico.
	struct ChannelMeasure {
		std::string label;
		ImVec4 color;
		const char *unit = "V";
		double peakToPeak = 0.0;
		double mean = 0.0;
		double rms = 0.0;
		double frequency = 0.0; // 0 = non stimabile (segnale costante o meno di 2 periodi)
	};

	// Stima la frequenza contando i fronti di salita attraverso il valor medio,
	// con un'isteresi del 5% dell'ampiezza picco-picco per non contare il rumore.
	// L'istante di ogni fronte è interpolato linearmente tra due campioni, così
	// la stima non è limitata dalla risoluzione di un campione.
	double EstimateFrequency(const std::vector<double> &samples, int first, int last, double dt, double mean, double peakToPeak)
	{
		if (peakToPeak < 1e-12 || last - first < 2)
			return 0.0;

		const double hysteresis = 0.05 * peakToPeak;
		const double upper = mean + hysteresis;
		const double lower = mean - hysteresis;

		bool high = samples[first] > mean;
		std::vector<double> risingTimes;
		for (int i = first + 1; i <= last; i++)
		{
			if (!high && samples[i] > upper)
			{
				high = true;
				const double fraction = (upper - samples[i - 1]) / (samples[i] - samples[i - 1]);
				risingTimes.push_back((i - 1 + fraction) * dt);
			}
			else if (high && samples[i] < lower)
				high = false;
		}

		if (risingTimes.size() < 2)
			return 0.0;

		return static_cast<double>(risingTimes.size() - 1) / (risingTimes.back() - risingTimes.front());
	}
}

// Determina quale componente o terminale si trova sotto il punto cliccato.
// Controlla in quest'ordine: i NodeView (compresi quelli ancorati a un terminale,
// che stanno sopra di esso), poi i terminali e il corpo dei componenti, infine i fili.
// Aggiorna selComp con il risultato; se nulla è trovato, imposta state = none.
void CircuitLab::UI::CheckClick(sf::Vector2i pos, SelectedComponent &selComp)
{
	// pos è in coordinate mondo; la tolleranza è definita in pixel di SCHERMO,
	// quindi va divisa per lo zoom (a zoom 2x, 7 px a schermo sono 3.5 unità mondo).
	const float tol = CLICK_TOLERANCE / m_zoom;
	sf::Vector2f posF(static_cast<float>(pos.x), static_cast<float>(pos.y));

	// NodeView per primi, sia liberi sia ancorati a un terminale: un NodeView appena
	// creato sta esattamente sopra il suo terminale, ma il pallino deve poter essere
	// preso (e trascinato) subito. Cliccarlo equivale a cliccare il terminale: la
	// connessione riguarda comunque lo stesso gruppo di fili. Il corpo del componente
	// resta raggiungibile per spostarlo.
	for (const auto &nv : m_nodeViewList)
	{
		if ((posF.x >= nv.position.x - tol) && (posF.x <= nv.position.x + tol) &&
			(posF.y >= nv.position.y - tol) && (posF.y <= nv.position.y + tol))
		{
			selComp.compId = -1;
			selComp.terminalIndex = -1;
			selComp.linkId = -1;
			selComp.nodeViewId = nv.id;
			selComp.state = SelectionState::nodeViewSelected;
			selComp.clickPos = FromSf(posF);
			return;
		}
	}

	for (const auto &comp : m_componentViewList)
	{
		const ComponentDesign &des = comp.GetComponentDesign();

		float cosAngle = static_cast<float>(std::cos(-1 * comp.GetRotation() * std::numbers::pi / 180.0));
		float sinAngle = static_cast<float>(std::sin(-1 * comp.GetRotation() * std::numbers::pi / 180.0));

		int dx = static_cast<int>(pos.x - comp.GetPosition().x);
		int dy = static_cast<int>(pos.y - comp.GetPosition().y);

		float x1 = dx * cosAngle - dy * sinAngle;
		float y1 = dx * sinAngle + dy * cosAngle;
		// Inverso dello specchio applicato nel disegno e nei terminali
		if (comp.IsMirrored())
			x1 = -x1;

		int i = 0;
		for (const auto &terminal : des.terminalOffset)
		{
			// Click dentro la zona di tolleranza del terminale?
			if ((x1 >= terminal.x - tol) && (x1 <= terminal.x + tol) &&
				(y1 >= terminal.y - tol) && (y1 <= terminal.y + tol))
			{
				selComp.compId = comp.GetComponentLink();
				selComp.terminalIndex = i;
				selComp.linkId = -1;
				selComp.nodeViewId = -1;
				selComp.state = SelectionState::terminalSelected;
				selComp.clickPos = Vec2(static_cast<float>(pos.x), static_cast<float>(pos.y));
				return;
			}
			i++;
		}

		// Click dentro il rettangolo del corpo del componente?
		if ((x1 >= -des.compWidth / 2) &&
			(x1 <= des.compWidth / 2) &&
			(y1 >= -des.compHeight / 2) &&
			(y1 <= des.compHeight / 2))
		{
			selComp.compId = comp.GetComponentLink();
			selComp.terminalIndex = -1;
			selComp.linkId = -1;
			selComp.nodeViewId = -1;
			selComp.state = SelectionState::componentSelected;
			selComp.clickPos = Vec2(static_cast<float>(pos.x), static_cast<float>(pos.y));
			return;
		}
	}

	// click su un filo (un tratto di bus, o il tap di un NodeView staccato dal terminale)
	for (auto const &link : m_linkViewList)
	{
		sf::Vector2f diffVec({ link.targetPos.x - link.startPos.x, link.targetPos.y - link.startPos.y });

		if (diffVec == sf::Vector2f(0.f, 0.f))
			continue;
		sf::Vector2f unitaryVec = diffVec.normalized();
		sf::Vector2f shrunkA({ link.startPos.x + unitaryVec.x * tol, link.startPos.y + unitaryVec.y * tol });
		sf::Vector2f shrunkB({ link.targetPos.x - unitaryVec.x * tol, link.targetPos.y - unitaryVec.y * tol });

		float dist = PointToStraightDistance(shrunkA, shrunkB, posF);

		if (dist <= tol &&
			posF.x >= std::min(shrunkA.x, shrunkB.x) - EPSILON &&
			posF.x <= std::max(shrunkA.x, shrunkB.x) + EPSILON &&
			posF.y >= std::min(shrunkA.y, shrunkB.y) - EPSILON &&
			posF.y <= std::max(shrunkA.y, shrunkB.y) + EPSILON)
		{
			selComp.compId = -1;
			selComp.terminalIndex = -1;
			selComp.linkId = link.id;
			selComp.nodeViewId = -1;
			selComp.state = SelectionState::linkSelected;
			selComp.clickPos = Vec2(static_cast<float>(pos.x), static_cast<float>(pos.y));
			LOG_DEBUG("CheckClick found link id: " << link.id);
			return;
		}

	}

	// Nessun componente trovato sotto il click
	selComp.compId = -1;
	selComp.terminalIndex = -1;
	selComp.linkId = -1;
	selComp.nodeViewId = -1;
	selComp.state = SelectionState::none;
	selComp.clickPos = FromSf(posF);
}

// Calcola le coordinate pixel dei due estremi di un collegamento tra terminali e nodeView.
// L'offset verticale del raggio sposta il punto di attacco sul bordo del cerchio
// del terminale, non sul suo centro.
CircuitLab::LinkView CircuitLab::UI::GetLinkCoords(int comp1, int term1, NodeView nodeView)
{
	sf::Vector2f pA, pB;

	for (const auto &comp : m_componentViewList)
	{
		if (comp.GetComponentLink() == comp1)
		{
			sf::Vector2f rotTerm = GetRotatedTerminalPos(comp, term1);
			pA.x = comp.GetPosition().x + rotTerm.x;
			pA.y = comp.GetPosition().y + rotTerm.y;
		}

	}

	LinkView link;
	link.id = ++m_linkViewIdCount;
	link.startPos = FromSf(pA);
	link.targetPos = nodeView.position;
	link.compIdA = comp1;
	link.termIndexA = term1;
	link.nodeViewId = nodeView.id;
	return link;
}

// Calcola la posizione ruotata di un terminale rispetto al centro del componente.
// Applica la matrice di rotazione 2D all'offset del terminale,
// tenendo conto del raggio per attaccare il filo al bordo del cerchio.
sf::Vector2f CircuitLab::UI::GetRotatedTerminalPos(const ComponentView &cw, int termIndex) const
{
	const ComponentDesign &des = cw.GetComponentDesign();
	float cosAngle = static_cast<float>(std::cos(cw.GetRotation() * std::numbers::pi / 180.0));
	float sinAngle = static_cast<float>(std::sin(cw.GetRotation() * std::numbers::pi / 180.0));

	// Il terminale si sposta di un raggio verso l'esterno lungo l'asse in cui il
	// suo lead è più lontano dal centro: in verticale per i terminali sopra/sotto
	// (resistore, collettore ed emettitore del transistor...), in orizzontale per
	// quelli laterali (base del transistor, a y = 0: spostarla in verticale la
	// faceva uscire dall'asse del suo lead). A parità di distanza (trasformatore)
	// resta in verticale, come prima.
	// Lo specchio (x -> -x) si applica nel riferimento locale, prima della rotazione
	const int offX = cw.IsMirrored() ? -des.terminalOffset[termIndex].x : des.terminalOffset[termIndex].x;
	const int offY = des.terminalOffset[termIndex].y;
	float x = static_cast<float>(offX);
	float y = static_cast<float>(offY);
	if (std::abs(offX) > std::abs(offY))
		x += (offX >= 0 ? 1 : -1) * static_cast<float>(des.terminalRadius);
	else
		y += (offY >= 0 ? 1 : -1) * static_cast<float>(des.terminalRadius);
	float x1 = x * cosAngle - y * sinAngle;
	float y1 = x * sinAngle + y * cosAngle;

	return sf::Vector2f({ x1, y1 });
}

void CircuitLab::UI::UpdateLinksForComponent(int compId)
{
	for (const auto &cv : m_componentViewList)
	{
		if (cv.GetComponentLink() != compId)
			continue;

		const ComponentDesign &des = cv.GetComponentDesign();
		for (int i = 0; i < static_cast<int>(des.terminalOffset.size()); i++)
		{
			sf::Vector2f rotTer = GetRotatedTerminalPos(cv, i);
			sf::Vector2f posTer(cv.GetPosition().x + rotTer.x, cv.GetPosition().y + rotTer.y);

			// Il filo del terminale ora parte da posTer; il NodeView ancorato lo segue
			// solo se è ancora agganciato (uno che l'utente ha trascinato altrove resta
			// dove sta, e il filo tra terminale e nodo si allunga).
			m_graph.MoveTerminal(compId, i, FromSf(posTer));
		}
		return;
	}
}

std::vector<sf::Vector2f> CircuitLab::UI::GetTerminalPositionbyCompId(int compId) const
{
	std::vector<sf::Vector2f> terminalsPos;
	for (auto &cv : m_componentViewList)
	{
		if (cv.GetComponentLink() == compId)
		{
			const ComponentDesign &des = cv.GetComponentDesign();
			for (int i = 0; i < des.terminalOffset.size(); i++)
			{
				sf::Vector2f rotTer = GetRotatedTerminalPos(cv, i);
				sf::Vector2f terPos;
				terPos.x = cv.GetPosition().x + rotTer.x;
				terPos.y = cv.GetPosition().y + rotTer.y;
				terminalsPos.emplace_back(terPos);
			}
			return terminalsPos;
		}
	}
	return terminalsPos;
}

const CircuitLab::NodeView &CircuitLab::UI::GetNodeViewById(int nodeViewId) const
{
	if (const NodeView *nv = m_graph.FindNodeView(nodeViewId))
		return *nv;

	throw std::runtime_error("NodeView not found for id: " + std::to_string(nodeViewId));
}

void CircuitLab::UI::UpdateNodeViewLinkIds(int nodeViewId, std::vector<int> linkViewIds)
{
	for (auto &nv : m_nodeViewList)
		if (nv.id == nodeViewId)
		{
			nv.linkViewIds = linkViewIds;
			return;
		}
}

void CircuitLab::UI::DeleteComponent(int id)
{
	// Rimuove la vista del componente
	m_componentViewList.erase(
		std::remove_if(m_componentViewList.begin(), m_componentViewList.end(),
			[id](const ComponentView &cw) {
				return cw.GetComponentLink() == id;
			}),
		m_componentViewList.end()
	);

	// Se è un Ground, si ricordano i terminali collegati con lui (nel disegno)
	// prima di toglierlo: quelli che restano uniti tra loro senza nessun'altra
	// massa vanno staccati dallo 0 nel Circuit.
	std::vector<TerminalRef> groundGroup;
	if (m_onGetComponentTypeById(id) == ComponentType::ground)
		for (int term = 0; term < 2; term++)
		{
			int nvId = m_graph.NodeViewIdOfTerminal(id, term);
			if (nvId == -1)
				continue;
			for (const auto &terminal : m_graph.TerminalsInGroup(nvId))
				if (terminal.first != id)
					groundGroup.push_back(terminal);
		}

	// Toglie i fili e i NodeView del componente; i terminali degli altri
	// componenti rimasti senza più fili tornano liberi anche nel Circuit.
	FreeTerminals(m_graph.RemoveComponent(id));
	DetachSurvivingGroupsFromGround(groundGroup);

	m_onDeleteComponent(id);
}

// Offset tra il punto del click e il centro dell'elemento da trascinare, in modo che
// durante il trascinamento l'elemento non "salti" sotto il cursore.
void CircuitLab::UI::SetDragOffsetFromComponent(int compId, sf::Vector2i pos)
{
	for (auto const &comp : m_componentViewList)
		if (comp.GetComponentLink() == compId)
		{
			m_compClickOffset.x = pos.x - comp.GetPosition().x;
			m_compClickOffset.y = pos.y - comp.GetPosition().y;
		}
}

void CircuitLab::UI::SetDragOffsetFromNodeView(int nodeViewId, sf::Vector2i pos)
{
	for (auto const &nv : m_nodeViewList)
		if (nv.id == nodeViewId)
		{
			m_compClickOffset.x = pos.x - nv.position.x;
			m_compClickOffset.y = pos.y - nv.position.y;
		}
}

// Cancella la selezione corrente (gruppo scelto col rettangolo, componente, nodo o filo).
// L'undo va spinto SOLO quando si sta davvero per cancellare, non ad ogni chiamata.
void CircuitLab::UI::DeleteSelection()
{
	if (!m_selectedComponentIds.empty() || !m_selectedNodeViewIds.empty())
	{
		PushUndo();

		// Cancella l'intero gruppo selezionato (componenti e NodeView liberi):
		// stessa procedura del singolo elemento qui sotto, una volta per
		// ciascuno (vedi DeleteComponent e il ramo nodeViewSelected).
		for (int id : m_selectedComponentIds)
			DeleteComponent(id);
		for (int id : m_selectedNodeViewIds)
			FreeTerminals(m_graph.RemoveFreeNodeView(id));
		m_selectedComponentIds.clear();
		m_selectedNodeViewIds.clear();

		m_selectedComponent.Reset();
	}
	else if (m_selectedComponent.state == SelectionState::componentSelected)
	{
		PushUndo();
		DeleteComponent(m_selectedComponent.compId);

		// Reset selezione
		m_selectedComponent.Reset();
	}
	else if (m_selectedComponent.state == SelectionState::linkSelected)
	{
		// Il disegno cambia per primo, poi il Circuit si riallinea su chi è rimasto collegato
		if (m_graph.CanRemoveWire(m_selectedComponent.linkId))
		{
			PushUndo();
			const auto groups = m_graph.RemoveWire(m_selectedComponent.linkId);
			if (m_onRegroupTerminals)
				m_onRegroupTerminals(groups);
		}

		m_selectedComponent.state = SelectionState::none;
		m_selectedComponent.linkId = -1;
	}
	else if (m_selectedComponent.state == SelectionState::nodeViewSelected)
	{
		PushUndo();

		// Si cancellano solo i nodi liberi (i loro vicini restano collegati tra
		// loro). Il NodeView di un terminale sparisce insieme al suo componente.
		FreeTerminals(m_graph.RemoveFreeNodeView(m_selectedComponent.nodeViewId));

		m_selectedComponent.state = SelectionState::none;
		m_selectedComponent.nodeViewId = -1;
	}
}

void CircuitLab::UI::RotateSelectedComponent()
{
	PushUndo();

	for (auto &cw : m_componentViewList)
		if (cw.GetComponentLink() == m_selectedComponent.compId)
		{
			cw.SetRotation(static_cast<float>(static_cast<int>(cw.GetRotation() + 45) % 360));
			// Ruotando attorno al centro il primo terminale si sposta: lo
			// si riaggancia alla griglia (no-op se l'aggancio è disattivato).
			SnapComponentToGrid(cw);
		}

	UpdateLinksForComponent(m_selectedComponent.compId);
}

void CircuitLab::UI::PlaceNewComponent(ComponentType type, sf::Vector2i pos)
{
	PushUndo();

	int id = m_onCircuitChange(type);
	AddViewComponent(id, ComponentDisplayName(type), type, Vec2(static_cast<float>(pos.x), static_cast<float>(pos.y)), DEFAULT_ROTATION);
	SnapComponentToGrid(m_componentViewList.back());
}

bool CircuitLab::UI::HandleGlobalShortcut(const sf::Event::KeyPressed &key)
{
	// Annulla/ripeti da tastiera, convenzione universale: Ctrl+Z annulla,
	// Ctrl+Y (o Ctrl+Shift+Z, alternativa comune su alcuni editor) ripete.
	bool ctrlHeld = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
		sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RControl);
	bool shiftHeld = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LShift) ||
		sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RShift);
	if (ctrlHeld && key.code == sf::Keyboard::Key::S)
		m_pendingFileAction = (shiftHeld || m_currentFilePath.empty()) ? FileAction::saveAs : FileAction::save;
	else if (ctrlHeld && key.code == sf::Keyboard::Key::N)
		NewCircuit();
	else if (ctrlHeld && key.code == sf::Keyboard::Key::O)
		m_pendingFileAction = FileAction::open;
	else if (ctrlHeld && key.code == sf::Keyboard::Key::Z && !shiftHeld && m_onUndo)
		m_onUndo();
	else if (ctrlHeld && ((key.code == sf::Keyboard::Key::Z && shiftHeld) || key.code == sf::Keyboard::Key::Y) && m_onRedo)
		m_onRedo();
	else if (key.code == sf::Keyboard::Key::F5)
		m_onSetSimulationStatus(SimulationStatus::running);
	else if (key.code == sf::Keyboard::Key::F6)
		m_onSetSimulationStatus(SimulationStatus::paused);
	else if (key.code == sf::Keyboard::Key::F7)
		m_onSetSimulationStatus(SimulationStatus::stopped);
	else
		return false;
	return true;
}

void CircuitLab::UI::HandleEvents()
{
	LeaveBenchIfNeeded();

	// --- Gestione eventi ---
	while (const std::optional event = m_window.pollEvent())
	{
		ImGui::SFML::ProcessEvent(m_window, *event);

		if (event->is<sf::Event::Closed>())
			m_window.close();

		else if (const auto *resizedEvent = event->getIf<sf::Event::Resized>())
			HandleResize(resizedEvent->size.x, resizedEvent->size.y);

		// Sul banco i gesti sono un'altra cosa: li gestisce la vista del laboratorio
		else if (m_labActive)
		{
			const auto *key = event->getIf<sf::Event::KeyPressed>();
			if (!key || !HandleGlobalShortcut(*key))
				m_lab->HandleEvent(*event, m_window);
		}

		else if (const auto *mouseEvent = event->getIf<sf::Event::MouseButtonPressed>())
		{
			// Da qui in poi tutto il codice lavora in coordinate MONDO (le stesse in
			// cui sono salvate le posizioni di componenti/nodi/fili): con lo zoom
			// non coincidono più coi pixel della finestra, quindi si converte una
			// volta sola qui. pixelPos resta disponibile per i test "sono sopra il
			// canvas o sopra il pannello?", che sono per loro natura in pixel.
			sf::Vector2i pixelPos = mouseEvent->position;
			auto pos = WorldPos(pixelPos);

			if (mouseEvent->button == sf::Mouse::Button::Left && (m_selectedComponent.state != SelectionState::draggingComponent && m_selectedComponent.state != SelectionState::draggingNodeView && m_selectedComponent.state != SelectionState::draggingSelection))
			{
				// Aggiunta componenti con tasto modificatore + click
				bool placedNode = false;
				if (m_placingType.has_value())
				{
					// Modalità di piazzamento (voce scelta dal menu Componenti): il click posa
					// il componente e non seleziona né collega nulla
					if (IsInCanvas(pixelPos) && !ImGui::GetIO().WantCaptureMouse)
						PlaceNewComponent(*m_placingType, pos);
					placedNode = true;
				}
				else if (IsInCanvas(pixelPos) && !ImGui::GetIO().WantCaptureMouse)
				{
					for (const ComponentTypeInfo &info : COMPONENT_TYPES)
						if (sf::Keyboard::isKeyPressed(static_cast<sf::Keyboard::Key>(
							static_cast<int>(sf::Keyboard::Key::A) + (info.shortcut - 'A'))))
							PlaceNewComponent(info.type, pos);
					if (sf::Keyboard::isKeyPressed(sf::Keyboard::Key::N))
					{
						// A differenza degli altri tasti, non passa da m_onCircuitChange/Circuit:
						// un nodo vuoto non è un componente, è puramente un punto di aggancio
						// visivo (nodeId -1, come un terminale mai collegato) a cui collegare
						// dei fili in seguito, esattamente come ai terminali di un componente.
						AddNodeView(-1, FromSf(SnapToGrid(sf::Vector2f(static_cast<float>(pos.x), static_cast<float>(pos.y)))));
						// Il nodo appena creato è esattamente sotto al cursore: senza questo
						// flag, la CheckClick qui sotto lo selezionerebbe subito da solo
						// (o, se un altro nodo era già selezionato da un click precedente,
						// li collegherebbe entrambi in automatico) — vogliamo invece che
						// piazzarlo sia un'azione a parte, non anche una selezione.
						placedNode = true;
					}
				}

				// Gestione selezione e collegamento terminali:
				// - 1° click su un terminale (o un link, o un nodeView): lo seleziona
				// - 2° click su un altro terminale/link/nodeView: crea il collegamento
				// nodeViewSelected va escluso qui esattamente come linkSelected — altrimenti
				// il primo click su un nodo (es. per unire due nodi piazzati con "N") veniva
				// subito sovrascritto da una CheckClick fresca invece di arrivare al ramo
				// sotto che gestisce il secondo click.
				if (!placedNode && m_selectedComponent.state != SelectionState::terminalSelected && m_selectedComponent.state != SelectionState::linkSelected && m_selectedComponent.state != SelectionState::nodeViewSelected && !ImGui::GetIO().WantCaptureMouse)
				{
					// Un click "fresco" (non il secondo di un collegamento) abbandona
					// sempre la selezione multipla precedente: se cade su spazio vuoto,
					// deseleziona (comportamento di sempre); se diventa un trascinamento
					// vero, il rilascio qui sotto la ripopola con quella nuova.
					m_selectedComponentIds.clear();
					m_selectedNodeViewIds.clear();

					CheckClick(pos, m_selectedComponent);

					// Un interruttore (o un deviatore) si apre/chiude, o cambia via,
					// cliccandoci sopra (il tasto sinistro qui seleziona soltanto — il
					// drag usa il tasto destro, vedi sotto — quindi il click non fa
					// altro che "selezionare", e possiamo far scattare il toggle sulla
					// stessa azione senza conflitti).
					if (m_selectedComponent.state == SelectionState::componentSelected &&
						IsToggleableByClick(m_onGetComponentTypeById(m_selectedComponent.compId)))
					{
						PushUndo();
						m_onToggleSwitch(m_selectedComponent.compId);
					}
					else if (m_selectedComponent.state == SelectionState::none)
					{
						// Click su spazio vuoto: potrebbe diventare un trascinamento a
						// rettangolo (selezione multipla). Si comincia a tracciarlo già da
						// qui; se al rilascio il rettangolo è troppo piccolo per essere un
						// vero trascinamento, non selezionerà nulla (identico a un semplice
						// click, che deve solo deselezionare — vedi sopra).
						m_selectingRect = true;
						m_selectionRectStart = sf::Vector2f(static_cast<float>(pos.x), static_cast<float>(pos.y));
						m_selectionRectCurrent = m_selectionRectStart;
					}
				}
				else if (!placedNode && !ImGui::GetIO().WantCaptureMouse &&
					(m_selectedComponent.state == SelectionState::terminalSelected ||
						m_selectedComponent.state == SelectionState::linkSelected ||
						m_selectedComponent.state == SelectionState::nodeViewSelected))
				{
					// Secondo click: dopo aver selezionato un terminale, un filo o un nodo,
					// un secondo elemento dello stesso tipo li collega con un filo. Se il
					// secondo click cade su altro (spazio vuoto, un corpo di componente) non
					// succede nulla e la prima selezione resta.
					SelectedComponent second;
					CheckClick(pos, second);

					if (second.state == SelectionState::terminalSelected ||
						second.state == SelectionState::linkSelected ||
						second.state == SelectionState::nodeViewSelected)
					{
						ConnectSelections(m_selectedComponent, second);

						m_selectedComponent.Reset();
					}
				}
			}
			else if (mouseEvent->button == sf::Mouse::Button::Middle)
			{
				// Inizia il pan solo se il click è sul canvas (non su barre/finestre ImGui)
				if (!ImGui::GetIO().WantCaptureMouse && IsInCanvas(pixelPos))
				{
					m_panning = true;
					m_panLastPixel = pixelPos;
				}
			}
			else if (mouseEvent->button == sf::Mouse::Button::Right)
			{
				// Durante il piazzamento il click destro lo termina, senza altri effetti
				if (m_placingType.has_value())
				{
					m_placingType.reset();
					continue;
				}

				if (!ImGui::GetIO().WantCaptureMouse) CheckClick(pos, m_selectedComponent);

				bool ctrlHeld = sf::Keyboard::isKeyPressed(sf::Keyboard::Key::LControl) ||
					sf::Keyboard::isKeyPressed(sf::Keyboard::Key::RControl);

				// Il click è caduto su un componente o un NodeView libero che fa già
				// parte della selezione multipla (rettangolo)? Allora si trascina
				// l'intero gruppo, non solo lui: vedi il ramo draggingSelection qui
				// sotto e in MouseMoved. m_selectedComponent.compId/nodeViewId (uno
				// dei due resta -1) identifica quale dei due è l'"ancora" del gruppo.
				bool clickedInSelection =
					(!m_selectedComponentIds.empty() &&
						(m_selectedComponent.state == SelectionState::componentSelected ||
							m_selectedComponent.state == SelectionState::terminalSelected) &&
						std::find(m_selectedComponentIds.begin(), m_selectedComponentIds.end(), m_selectedComponent.compId) != m_selectedComponentIds.end()) ||
					(!m_selectedNodeViewIds.empty() &&
						m_selectedComponent.state == SelectionState::nodeViewSelected &&
						std::find(m_selectedNodeViewIds.begin(), m_selectedNodeViewIds.end(), m_selectedComponent.nodeViewId) != m_selectedNodeViewIds.end());

				if (clickedInSelection)
				{
					PushUndo();

					// L'ancora (il componente o il NodeView sotto il click) fa da
					// riferimento: in MouseMoved lo spostamento si calcola su di lei e
					// si applica identico a tutto il resto del gruppo, per mantenerne
					// la disposizione relativa.
					if (m_selectedComponent.compId != -1)
					{
						SetDragOffsetFromComponent(m_selectedComponent.compId, pos);
					}
					else
					{
						SetDragOffsetFromNodeView(m_selectedComponent.nodeViewId, pos);
					}
					m_selectedComponent.state = SelectionState::draggingSelection;
				}
				else if (ctrlHeld && m_selectedComponent.state == SelectionState::linkSelected)
				{
					// Split: Ctrl+drag destro su un filo lo stacca dal suo NodeView
					// in un nuovo hub (stesso nodo elettrico, nessuna chiamata al
					// Circuit), e inizia subito a trascinarlo come un nodo normale.
					PushUndo();
					m_selectedComponentIds.clear();
					m_selectedNodeViewIds.clear();
					int newNodeViewId = m_graph.InsertNodeOnBusEdge(m_selectedComponent.linkId, m_selectedComponent.clickPos);
					if (newNodeViewId != -1)
					{
						m_selectedComponent.compId = -1;
						m_selectedComponent.terminalIndex = -1;
						m_selectedComponent.linkId = -1;
						m_selectedComponent.nodeViewId = newNodeViewId;

						SetDragOffsetFromNodeView(newNodeViewId, pos);
						m_selectedComponent.state = SelectionState::draggingNodeView;
					}
				}
				else if (m_selectedComponent.state == SelectionState::componentSelected ||
					m_selectedComponent.state == SelectionState::terminalSelected)
				{
					// Un componente fuori dal gruppo selezionato abbandona la selezione
					// multipla (stessa logica del click sinistro, vedi sopra).
					PushUndo();
					m_selectedComponentIds.clear();
					m_selectedNodeViewIds.clear();
					SetDragOffsetFromComponent(m_selectedComponent.compId, pos);
					m_selectedComponent.state = SelectionState::draggingComponent;
				}
				else if (m_selectedComponent.state == SelectionState::nodeViewSelected)
				{
					PushUndo();
					m_selectedComponentIds.clear();
					m_selectedNodeViewIds.clear();
					SetDragOffsetFromNodeView(m_selectedComponent.nodeViewId, pos);
					m_selectedComponent.state = SelectionState::draggingNodeView;
				}
			}
		}
		else if (const auto *mouseMovedEvent = event->getIf<sf::Event::MouseMoved>())
		{
			if (m_panning)
			{
				// Lo spostamento in pixel va diviso per lo zoom per diventare unità mondo;
				// il segno è negativo perché è la vista a muoversi in senso opposto al
				// cursore (il circuito segue la mano).
				sf::Vector2i deltaPx = mouseMovedEvent->position - m_panLastPixel;
				m_view.move(-sf::Vector2f(static_cast<float>(deltaPx.x), static_cast<float>(deltaPx.y)) / m_zoom);
				m_panLastPixel = mouseMovedEvent->position;
			}

			auto pos = WorldPos(mouseMovedEvent->position);
			Vec2 newPos;

			if (m_selectingRect)
				m_selectionRectCurrent = sf::Vector2f(static_cast<float>(pos.x), static_cast<float>(pos.y));

			// Il trascinamento resta confinato alla porzione di mondo oggi visibile
			// (prima coincideva con [0, larghezza canvas] x [0, altezza]).
			const sf::Vector2f viewHalf = m_view.getSize() / 2.0f;
			const sf::Vector2f viewMin = m_view.getCenter() - viewHalf;
			const sf::Vector2f viewMax = m_view.getCenter() + viewHalf;

			if (m_selectedComponent.state == SelectionState::draggingComponent)
			{
				newPos.x = std::clamp(pos.x - m_compClickOffset.x, viewMin.x, viewMax.x);
				newPos.y = std::clamp(pos.y - m_compClickOffset.y, viewMin.y, viewMax.y);

				for (auto &cw : m_componentViewList)
					if (cw.GetComponentLink() == m_selectedComponent.compId)
					{
						cw.SetPosition(newPos);
						SnapComponentToGrid(cw);
					}

				UpdateLinksForComponent(m_selectedComponent.compId);
			}
			else if (m_selectedComponent.state == SelectionState::draggingSelection)
			{
				newPos.x = std::clamp(pos.x - m_compClickOffset.x, viewMin.x, viewMax.x);
				newPos.y = std::clamp(pos.y - m_compClickOffset.y, viewMin.y, viewMax.y);

				// Si sposta l'intero gruppo di UNA distanza sola (delta), non un
				// componente/nodo alla volta ciascuno con il proprio snap: quest'ultimo
				// romperebbe le distanze relative tra loro, agganciando ciascuno alla
				// griglia più vicina indipendentemente dagli altri. Il delta si ricava
				// dallo spostamento dell'"ancora" sotto il click, che può essere un
				// componente o un NodeView libero (vedi il ramo Right/clickedInSelection
				// sopra: solo uno dei due id è valorizzato).
				sf::Vector2f anchorPos;
				if (m_selectedComponent.compId != -1)
				{
					for (const auto &cw : m_componentViewList)
						if (cw.GetComponentLink() == m_selectedComponent.compId)
							anchorPos = { cw.GetPosition().x, cw.GetPosition().y };
				}
				else
				{
					for (const auto &nv : m_nodeViewList)
						if (nv.id == m_selectedComponent.nodeViewId)
							anchorPos = ToSf(nv.position);
				}

				const sf::Vector2f snappedAnchor = SnapToGrid(sf::Vector2f(newPos.x, newPos.y));
				const sf::Vector2f delta(snappedAnchor.x - anchorPos.x, snappedAnchor.y - anchorPos.y);

				for (auto &cw : m_componentViewList)
				{
					if (std::find(m_selectedComponentIds.begin(), m_selectedComponentIds.end(), cw.GetComponentLink()) == m_selectedComponentIds.end())
						continue;

					cw.SetPosition(Vec2(cw.GetPosition().x + delta.x, cw.GetPosition().y + delta.y));
					UpdateLinksForComponent(cw.GetComponentLink());
				}

				// Gli altri NodeView del gruppo (liberi, o ancorati il cui componente
				// NON è anche lui nel gruppo) si spostano allo stesso modo. Un
				// ancorato il cui componente è anch'esso selezionato va invece
				// SALTATO: lo ha già spostato il loop sopra (via UpdateLinksForComponent
				// -> MoveTerminal), e rifarlo qui lo sposterebbe due volte. Un
				// ancorato "orfano" dal gruppo si stacca dal terminale esattamente
				// come nel trascinamento singolo: il filo verso il terminale diventa visibile.
				for (const auto &nv : m_nodeViewList)
				{
					if (std::find(m_selectedNodeViewIds.begin(), m_selectedNodeViewIds.end(), nv.id) == m_selectedNodeViewIds.end())
						continue;

					bool followsSelectedComponent = nv.attached && nv.anchorCompId != -1 &&
						std::find(m_selectedComponentIds.begin(), m_selectedComponentIds.end(), nv.anchorCompId) != m_selectedComponentIds.end();
					if (followsSelectedComponent)
						continue;

					m_graph.DetachIfAnchored(nv.id);
					UpdateLinksForNodeView(nv.id, sf::Vector2f(nv.position.x + delta.x, nv.position.y + delta.y));
				}
			}
			else if (m_selectedComponent.state == SelectionState::draggingNodeView)
			{
				// Sotto la soglia, dalla posizione del click che ha avviato il
				// trascinamento, non si muove ancora nulla: un pallino ancorato resta
				// agganciato (vedi NODE_DRAG_THRESHOLD).
				const sf::Vector2f delta(pos.x - m_selectedComponent.clickPos.x, pos.y - m_selectedComponent.clickPos.y);
				const float dragThreshold = NODE_DRAG_THRESHOLD / m_zoom;
				if (delta.x * delta.x + delta.y * delta.y >= dragThreshold * dragThreshold)
				{
					sf::Vector2f nodePos = SnapToGrid(sf::Vector2f(
						std::clamp(pos.x - m_compClickOffset.x, viewMin.x, viewMax.x),
						std::clamp(pos.y - m_compClickOffset.y, viewMin.y, viewMax.y)));

					// Un NodeView ancorato a un terminale, appena lo si sposta davvero, si
					// stacca: da lì in poi non segue più il componente e il filo tra
					// terminale e nodo si vede.
					m_graph.DetachIfAnchored(m_selectedComponent.nodeViewId);
					UpdateLinksForNodeView(m_selectedComponent.nodeViewId, nodePos);
				}
			}
		}
		else if (const auto *wheelEvent = event->getIf<sf::Event::MouseWheelScrolled>())
		{
			// Zoom con la rotellina, ancorato al cursore: il punto del circuito
			// sotto il mouse resta fermo sullo schermo mentre si zooma. Ignorato
			// sopra il pannello/oscilloscopio (dove la rotellina serve a ImGui/ImPlot).
			if (wheelEvent->wheel == sf::Mouse::Wheel::Vertical &&
				!ImGui::GetIO().WantCaptureMouse &&
				IsInCanvas(wheelEvent->position))
			{
				const sf::Vector2f before = m_window.mapPixelToCoords(wheelEvent->position, m_view);

				m_zoom = std::clamp(m_zoom * std::pow(ZOOM_STEP, wheelEvent->delta), ZOOM_MIN, ZOOM_MAX);
				UpdateCanvasView();

				const sf::Vector2f after = m_window.mapPixelToCoords(wheelEvent->position, m_view);
				m_view.move(before - after);
			}
		}
		else if (const auto *mouseReleasedEvent = event->getIf<sf::Event::MouseButtonReleased>())
		{
			if (mouseReleasedEvent->button == sf::Mouse::Button::Right)
			{
				// Un NodeView ancorato rilasciato vicino al suo terminale si riaggancia:
				// torna sul terminale e riprende a seguirlo.
				if (m_selectedComponent.state == SelectionState::draggingNodeView)
				{
					const NodeView *dragged = m_graph.FindNodeView(m_selectedComponent.nodeViewId);
					if (dragged && dragged->anchorCompId != -1)
					{
						const std::vector<sf::Vector2f> terminals = GetTerminalPositionbyCompId(dragged->anchorCompId);
						if (dragged->anchorTermIndex >= 0 && dragged->anchorTermIndex < static_cast<int>(terminals.size()))
							m_graph.TryReattach(dragged->id, FromSf(terminals[dragged->anchorTermIndex]), (CLICK_TOLERANCE + NODE_RADIUS) / m_zoom);
					}
				}
				m_selectedComponent.state = SelectionState::none;
			}
			else if (mouseReleasedEvent->button == sf::Mouse::Button::Middle)
				m_panning = false;
			else if (mouseReleasedEvent->button == sf::Mouse::Button::Left && m_selectingRect)
			{
				m_selectingRect = false;

				const sf::Vector2f rectMin(std::min(m_selectionRectStart.x, m_selectionRectCurrent.x), std::min(m_selectionRectStart.y, m_selectionRectCurrent.y));
				const sf::Vector2f rectMax(std::max(m_selectionRectStart.x, m_selectionRectCurrent.x), std::max(m_selectionRectStart.y, m_selectionRectCurrent.y));

				// Sotto questa soglia (in unità mondo, come NODE_DRAG_THRESHOLD) non è
				// un vero trascinamento ma il tremolio di un semplice click: niente da
				// selezionare (il click ha già deselezionato tutto, vedi sopra).
				const float threshold = NODE_DRAG_THRESHOLD / m_zoom;
				if (rectMax.x - rectMin.x >= threshold || rectMax.y - rectMin.y >= threshold)
				{
					// Un componente è "dentro" il rettangolo se il suo centro lo è:
					// più semplice e robusto di un test sul rettangolo ruotato del
					// corpo, e sufficiente per selezionare a mano libera un gruppo.
					for (const auto &cw : m_componentViewList)
					{
						const Vec2 &p = cw.GetPosition();
						if (p.x >= rectMin.x && p.x <= rectMax.x && p.y >= rectMin.y && p.y <= rectMax.y)
							m_selectedComponentIds.push_back(cw.GetComponentLink());
					}

					// Qualunque NodeView, ancorato o libero: un pallino visibile dentro il
					// rettangolo si aspetta di essere selezionato, indipendentemente dal
					// fatto che segua già un terminale. Il trascinamento (vedi
					// draggingSelection in MouseMoved) distingue i due casi da solo, per
					// non spostare due volte un nodo il cui componente è anch'esso nel gruppo.
					for (const auto &nv : m_nodeViewList)
					{
						if (nv.position.x >= rectMin.x && nv.position.x <= rectMax.x && nv.position.y >= rectMin.y && nv.position.y <= rectMax.y)
							m_selectedNodeViewIds.push_back(nv.id);
					}
				}
			}
		}
		else if (const auto *keyboardEvent = event->getIf<sf::Event::KeyPressed>())
		{
			if (m_selectedComponent.state == SelectionState::componentSelected && keyboardEvent->code == sf::Keyboard::Key::Q)
				RotateSelectedComponent();

			// Esc termina la modalità di piazzamento
			if (keyboardEvent->code == sf::Keyboard::Key::Escape)
				m_placingType.reset();

			// Canc elimina la selezione (il corpo è in DeleteSelection), una volta per pressione:
			// DeleteSelection svuota la selezione che ha appena cancellato, quindi le ripetizioni
			// del tasto tenuto premuto non fanno più nulla. Non si attiva mentre si scrive in un
			// campo di testo né durante un trascinamento.
			if (keyboardEvent->code == sf::Keyboard::Key::Delete && !ImGui::GetIO().WantTextInput &&
				m_selectedComponent.state != SelectionState::draggingComponent &&
				m_selectedComponent.state != SelectionState::draggingNodeView &&
				m_selectedComponent.state != SelectionState::draggingSelection)
				DeleteSelection();

			// F = specchia (flip) il componente selezionato. Non si attiva mentre si scrive in
			// un campo di testo (es. il nome del file, che può contenere una "f").
			if (m_selectedComponent.state == SelectionState::componentSelected && keyboardEvent->code == sf::Keyboard::Key::F &&
				!ImGui::GetIO().WantTextInput)
				MirrorComponent(m_selectedComponent.compId);

			// Alternativa da tastiera al click per aprire/chiudere un interruttore
			// (o cambiare via a un deviatore) selezionato, comoda per toggle
			// ripetuti senza dover ricliccare ogni volta.
			if (m_selectedComponent.state == SelectionState::componentSelected &&
				keyboardEvent->code == sf::Keyboard::Key::Space &&
				IsToggleableByClick(m_onGetComponentTypeById(m_selectedComponent.compId)))
			{
				PushUndo();
				m_onToggleSwitch(m_selectedComponent.compId);
			}

			HandleGlobalShortcut(*keyboardEvent);
		}
	}
}

// Lato in pixel delle icone del menu Componenti: più alte, il menu non sta in una finestra di 720 pixel
static constexpr unsigned int PALETTE_ICON_SIZE = 24;

void CircuitLab::UI::BuildPaletteIcons()
{
	// Vista di 52x52 unità mondo centrata sull'origine: ogni simbolo si estende al più a
	// +-26 unità (gli avvolgimenti del trasformatore, i più larghi di tutti quelli
	// disegnati da ComponentView::DrawSymbol).
	const sf::View iconView(sf::Vector2f{ 0.0f, 0.0f }, sf::Vector2f{ 52.0f, 52.0f });

	// La texture è grande quanto l'icona mostrata: disegnata più grande e poi ridotta,
	// le linee da un pixel si perderebbero. L'antialiasing salva i contorni dei cerchi.
	sf::ContextSettings settings;
	settings.antiAliasingLevel = 4;

	for (const auto &category : ComponentPalette())
		for (const auto &entry : category.entries)
		{
			if (m_paletteIcons.contains(entry.type))
				continue;

			auto [it, inserted] = m_paletteIcons.try_emplace(entry.type, sf::Vector2u{ PALETTE_ICON_SIZE, PALETTE_ICON_SIZE }, settings);
			sf::RenderTexture &icon = it->second;
			icon.setView(iconView);
			icon.clear(sf::Color::Transparent);

			// Componente "di scena" solo per il disegno: posizione all'origine
			// (centro di iconView) e rotazione nulla; componentLink/name non
			// contano, questa istanza non verrà mai collegata al circuito.
			// waveForm=dcWaveForm e switchClosed=false scelgono, per i pochi tipi
			// a cui si applicano, la posa più riconoscibile a icona piccola
			// (il "+/-" del generatore, la lama aperta dello switch/deviatore).
			ComponentView preview(0, Vec2(0.0f, 0.0f), 0.0f, "", entry.type);
			preview.DrawSymbol(icon, sf::Color::White, WaveFormType::dcWaveForm, false);
			icon.display();
		}
}

namespace {
	// Messaggio per un esito di simulazione che non è un successo (nullptr se va tutto bene)
	const char *SimulationMessage(CircuitLab::SimulationResult result)
	{
		using CircuitLab::SimulationResult;
		switch (result)
		{
		case SimulationResult::solve_error:           return "Circuito non risolvibile!";
		case SimulationResult::empty_circuit:         return "Il circuito non contiene componenti!";
		case SimulationResult::only_ground_circuit:   return "Il circuito contiene solo componenti ground!";
		case SimulationResult::disconnected_terminal: return "Circuito non valido: c'e' un terminale scollegato o un ramo aperto. Simulazione interrotta.";
		case SimulationResult::no_convergence:        return "La simulazione non converge (componente non lineare).";
		default:                                      return nullptr;
		}
	}
}

void CircuitLab::UI::NewCircuit()
{
	m_onNew();
	m_currentFilePath.clear();
	m_placingType.reset();
	m_openExample = nullptr;
}

// Barra dei menu. Le voci duplicano i comandi che prima stavano nel pannello laterale; le
// scorciatoie indicate a destra sono quelle gestite in HandleEvents.
void CircuitLab::UI::DrawMainMenuBar()
{
	if (!ImGui::BeginMainMenuBar())
		return;

	m_menuBarHeight = ImGui::GetWindowSize().y;

	const SimulationStatus status = m_onGetSimulationStatus ? m_onGetSimulationStatus() : SimulationStatus::stopped;

	if (ImGui::BeginMenu("File"))
	{
		if (ImGui::MenuItem("Nuovo", "Ctrl+N"))
			NewCircuit();

		// Le azioni su file aprono la finestra di scelta file di sistema (a fine frame, vedi
		// ProcessPendingFileAction); "Salva" la salta se il file è già noto
		if (ImGui::MenuItem("Apri...", "Ctrl+O"))
			m_pendingFileAction = FileAction::open;
		if (ImGui::MenuItem("Salva", "Ctrl+S"))
			m_pendingFileAction = m_currentFilePath.empty() ? FileAction::saveAs : FileAction::save;
		if (ImGui::MenuItem("Salva con nome...", "Ctrl+Maiusc+S"))
			m_pendingFileAction = FileAction::saveAs;

		ImGui::Separator();
		if (ImGui::MenuItem("Esci"))
			m_window.close();
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Modifica"))
	{
		const bool canUndo = m_onCanUndo && m_onCanUndo();
		const bool canRedo = m_onCanRedo && m_onCanRedo();
		if (ImGui::MenuItem("Annulla", "Ctrl+Z", false, canUndo))
			m_onUndo();
		if (ImGui::MenuItem("Ripeti", "Ctrl+Y", false, canRedo))
			m_onRedo();

		ImGui::Separator();
		const bool componentSelected = m_selectedComponent.state == SelectionState::componentSelected;
		const bool anySelection = componentSelected || !m_selectedComponentIds.empty() || !m_selectedNodeViewIds.empty() ||
			m_selectedComponent.state == SelectionState::nodeViewSelected || m_selectedComponent.state == SelectionState::linkSelected;
		if (ImGui::MenuItem("Elimina selezione", "Canc", false, anySelection))
			DeleteSelection();
		if (ImGui::MenuItem("Ruota di 45 gradi", "Q", false, componentSelected))
			RotateSelectedComponent();
		if (ImGui::MenuItem("Specchia", "F", false, componentSelected))
			MirrorComponent(m_selectedComponent.compId);
		ImGui::EndMenu();
	}

	// Sul banco i pezzi si prendono dal cassetto
	if (ImGui::BeginMenu("Componenti", !m_labActive))
	{
		ImGui::TextDisabled("Scegli un componente, poi click sul canvas per posarlo.");
		constexpr float ICON_SIZE = static_cast<float>(PALETTE_ICON_SIZE);
		for (const auto &category : ComponentPalette())
		{
			ImGui::SeparatorText(category.name);
			for (const auto &entry : category.entries)
			{
				ImGui::PushID(static_cast<int>(entry.type));
				// L'intera riga (alta come l'icona) è cliccabile: icona ed etichetta si
				// disegnano sopra la voce, che lascia sovrapporre gli elementi successivi
				const ImVec2 rowStart = ImGui::GetCursorScreenPos();
				const bool placing = m_placingType.has_value() && *m_placingType == entry.type;
				if (ImGui::Selectable("##place", placing, ImGuiSelectableFlags_AllowOverlap, ImVec2(0.0f, ICON_SIZE)))
					m_placingType = entry.type;
				ImGui::SetCursorScreenPos(rowStart);
				ImGui::Image(m_paletteIcons.at(entry.type), { ICON_SIZE, ICON_SIZE });
				ImGui::SameLine();
				ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (ICON_SIZE - ImGui::GetTextLineHeight()) * 0.5f);
				ImGui::TextUnformatted(entry.label);
				ImGui::PopID();
			}
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Simulazione"))
	{
		if (ImGui::MenuItem("Avvia", "F5", false, status != SimulationStatus::running))
			m_onSetSimulationStatus(SimulationStatus::running);
		if (ImGui::MenuItem("Pausa", "F6", false, status == SimulationStatus::running))
			m_onSetSimulationStatus(SimulationStatus::paused);
		if (ImGui::MenuItem("Stop", "F7", false, status != SimulationStatus::stopped))
			m_onSetSimulationStatus(SimulationStatus::stopped);

		ImGui::Separator();
		if (ImGui::BeginMenu("Passo di tempo"))
		{
			for (std::size_t i = 0; i < TIMESTEP_COUNT; i++)
				if (ImGui::MenuItem(TIMESTEPS[i].name, nullptr, m_hSimIndex == static_cast<int>(i)))
				{
					m_hSimIndex = static_cast<int>(i);
					m_onSetHSim(TIMESTEPS[i].seconds);
				}
			ImGui::EndMenu();
		}
		if (ImGui::BeginMenu("Velocita'"))
		{
			for (std::size_t i = 0; i < SPEED_COUNT; i++)
				if (ImGui::MenuItem(SPEEDS[i].name, nullptr, m_simSpeedIndex == static_cast<int>(i)))
				{
					m_simSpeedIndex = static_cast<int>(i);
					m_onSetSimSpeed(SPEEDS[i].multiplier);
				}
			ImGui::EndMenu();
		}

		ImGui::Separator();
		if (ImGui::MenuItem("Parti dal punto di lavoro DC", nullptr, &m_startFromDc))
			m_onSetStartFromDc(m_startFromDc);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("All'avvio (e dopo Apri o un cambio di timestep) i condensatori partono\n"
				"gia' carichi e gli induttori gia' a regime, invece che scarichi:\n"
				"niente transitorio di assestamento (es. 25 s di un amplificatore\n"
				"accoppiato in alternata).\n"
				"Lascialo spento per vedere la carica da zero e per gli oscillatori\n"
				"(un multivibratore partendo dal regime resta fermo).");
		if (ImGui::MenuItem("Riparti dal punto DC"))
			m_onRestartFromDc();
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("Azzera il tempo e riparte adesso dallo stato di regime.");
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Esempi"))
	{
		if (m_examples.empty())
			ImGui::TextDisabled("Nessun esempio trovato (cartella \"examples\")");
		for (const ExampleCategory &category : m_examples)
		{
			if (!ImGui::BeginMenu(category.name.c_str()))
				continue;
			for (const CircuitExample &example : category.examples)
			{
				if (ImGui::MenuItem(example.title.c_str(), nullptr, m_openExample == &example))
					m_pendingExample = &example;
				if (ImGui::BeginItemTooltip())
				{
					ImGui::PushTextWrapPos(420.0f);
					ImGui::TextUnformatted(example.description.c_str());
					ImGui::PopTextWrapPos();
					ImGui::EndTooltip();
				}
			}
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}

	if (ImGui::BeginMenu("Visualizza"))
	{
		ImGui::MenuItem("Oscilloscopio", nullptr, &m_showOscilloscope);
		ImGui::MenuItem("Risultati", nullptr, &m_showResults);

		ImGui::Separator();
		ImGui::MenuItem("Pallini della corrente", nullptr, &m_showParticles);

		// Il moltiplicatore agisce sulla velocità con cui i pallini avanzano (che resta
		// proporzionale alla corrente): con correnti alte, o che cambiano verso troppo in
		// fretta, rallentarli permette di seguire il movimento. Scala logaritmica: i valori
		// utili vanno da 1x (come prima) fino a mille volte più lenti.
		ImGui::BeginDisabled(!m_showParticles);
		ImGui::SetNextItemWidth(160.0f);
		ImGui::SliderFloat("Velocita' pallini", &m_particleSpeed, 0.001f, 1.0f, "%.3fx", ImGuiSliderFlags_Logarithmic);
		if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
			ImGui::SetTooltip("Rallenta il movimento dei pallini (1x = velocita' reale,\nsempre proporzionale alla corrente).");
		ImGui::EndDisabled();

		ImGui::Separator();
		ImGui::MenuItem("Griglia", nullptr, &m_showGrid);
		ImGui::MenuItem("Aggancia alla griglia", nullptr, &m_snapToGrid);
		if (ImGui::BeginMenu("Passo griglia"))
		{
			for (const int size : { 10, 20, 40 })
				if (ImGui::MenuItem(std::to_string(size).c_str(), nullptr, m_gridSize == size))
					m_gridSize = size;
			ImGui::EndMenu();
		}

		ImGui::Separator();
		if (ImGui::MenuItem("Reimposta zoom"))
			ResetZoom();
		ImGui::EndMenu();
	}

	ImGui::EndMainMenuBar();
}

// Comandi di simulazione sempre a portata di mano, sotto il menu
void CircuitLab::UI::DrawToolbar()
{
	ImGui::SetNextWindowPos({ 0.0f, m_menuBarHeight });
	ImGui::SetNextWindowSize({ static_cast<float>(m_width), TOOLBAR_HEIGHT });
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
	if (!ImGui::Begin("##toolbar", nullptr, flags))
	{
		ImGui::End();
		return;
	}

	const SimulationStatus status = m_onGetSimulationStatus ? m_onGetSimulationStatus() : SimulationStatus::stopped;

	// Il pulsante dello stato attuale è evidenziato
	auto stateButton = [&](const char *label, SimulationStatus target, bool enabled)
	{
		const bool active = status == target;
		if (active)
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		ImGui::BeginDisabled(!enabled);
		const bool clicked = ImGui::Button(label);
		ImGui::EndDisabled();
		if (active)
			ImGui::PopStyleColor();
		if (clicked)
			m_onSetSimulationStatus(target);
	};

	auto viewButton = [&](const char *label, bool lab)
	{
		const bool active = m_labActive == lab;
		if (active)
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		const bool clicked = ImGui::Button(label);
		if (active)
			ImGui::PopStyleColor();
		if (clicked && !active)
			SetLabActive(lab);
	};
	viewButton("Schema", false);
	ImGui::SameLine();
	viewButton("Laboratorio", true);
	ImGui::SameLine(0.0f, 24.0f);

	// Sul banco c'è solo l'interruttore generale, e le impostazioni di simulazione restano nascoste
	if (m_labActive)
	{
		stateButton("Accendi", SimulationStatus::running, status != SimulationStatus::running);
		ImGui::SameLine();
		stateButton("Spegni", SimulationStatus::stopped, status != SimulationStatus::stopped);
		DrawBenchChoices();
		ImGui::End();
		return;
	}

	stateButton("Avvia", SimulationStatus::running, status != SimulationStatus::running);
	ImGui::SameLine();
	stateButton("Pausa", SimulationStatus::paused, status == SimulationStatus::running);
	ImGui::SameLine();
	stateButton("Stop", SimulationStatus::stopped, status != SimulationStatus::stopped);

	ImGui::SameLine(0.0f, 24.0f);
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Passo");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(90.0f);
	if (ImGui::BeginCombo("##timestep", TIMESTEPS[m_hSimIndex].name))
	{
		for (std::size_t i = 0; i < TIMESTEP_COUNT; i++)
			if (ImGui::Selectable(TIMESTEPS[i].name, m_hSimIndex == static_cast<int>(i)))
			{
				m_hSimIndex = static_cast<int>(i);
				m_onSetHSim(TIMESTEPS[i].seconds);
			}
		ImGui::EndCombo();
	}

	ImGui::SameLine(0.0f, 16.0f);
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Velocita'");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(90.0f);
	if (ImGui::BeginCombo("##speed", SPEEDS[m_simSpeedIndex].name))
	{
		for (std::size_t i = 0; i < SPEED_COUNT; i++)
			if (ImGui::Selectable(SPEEDS[i].name, m_simSpeedIndex == static_cast<int>(i)))
			{
				m_simSpeedIndex = static_cast<int>(i);
				m_onSetSimSpeed(SPEEDS[i].multiplier);
			}
		ImGui::EndCombo();
	}

	ImGui::End();
}

// Sulla barra del banco: per chi è il laboratorio e i montaggi già pronti
void CircuitLab::UI::DrawBenchChoices()
{
	ImGui::SameLine(0.0f, 24.0f);
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Livello");
	auto levelButton = [this](const char *label, Lab::Level level)
	{
		ImGui::SameLine();
		const bool active = m_lab->GetLevel() == level;
		if (active)
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
		const bool clicked = ImGui::Button(label);
		if (active)
			ImGui::PopStyleColor();
		if (clicked)
			m_lab->SetLevel(level);
	};
	levelButton("Medie", Lab::Level::middleSchool);
	levelButton("Istituto tecnico", Lab::Level::technical);

	ImGui::SameLine(0.0f, 24.0f);
	if (ImGui::Button("Montaggi pronti"))
		ImGui::OpenPopup("##benchExamples");
	if (ImGui::BeginPopup("##benchExamples"))
	{
		for (const ExampleCategory &category : m_examples)
			for (const CircuitExample &example : category.examples)
				if (example.bench && ImGui::MenuItem(example.title.c_str(), nullptr, m_openExample == &example))
					m_pendingExample = &example;
		ImGui::EndPopup();
	}
}

// Barra in fondo: stato e tempo simulato, file corrente, eventuali errori, modalità di
// piazzamento e zoom
void CircuitLab::UI::DrawStatusBar()
{
	ImGui::SetNextWindowPos({ 0.0f, static_cast<float>(m_height) - STATUS_BAR_HEIGHT });
	ImGui::SetNextWindowSize({ static_cast<float>(m_width), STATUS_BAR_HEIGHT });
	const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav;
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 4.0f));
	if (!ImGui::Begin("##statusbar", nullptr, flags))
	{
		ImGui::End();
		ImGui::PopStyleVar();
		return;
	}

	const SimulationStatus status = m_onGetSimulationStatus ? m_onGetSimulationStatus() : SimulationStatus::stopped;
	const char *statusName = status == SimulationStatus::running ? "In esecuzione" :
		status == SimulationStatus::paused ? "In pausa" : "Fermo";

	// Velocità effettiva misurata: quella richiesta è un tetto, non una
	// garanzia — se il calcolo di uno step costa troppo (circuito pesante,
	// timestep piccolo, build Debug) la simulazione resta più lenta.
	const double simNow = m_onGetSimulationTime();
	const double wallNow = ImGui::GetTime();
	if (wallNow - m_speedSampleWall >= 0.5)
	{
		// Tempo simulato azzerato nel frattempo (Load, New, cambio timestep): campione scartato
		if (simNow >= m_speedSampleSim)
			m_measuredSpeed = (simNow - m_speedSampleSim) / (wallNow - m_speedSampleWall);
		m_speedSampleWall = wallNow;
		m_speedSampleSim = simNow;
	}
	// %.3g e non %.1f: alle velocità lente (0.01x) una sola cifra decimale mostrerebbe "0.0x"
	if (m_labActive)
		ImGui::TextUnformatted(status == SimulationStatus::stopped ? "Banco spento" :
			status == SimulationStatus::paused ? "Banco in pausa" : "Banco acceso");
	else
		ImGui::Text("%s  |  Tempo simulato: %s  (%.3gx)", statusName, FormatEngineering(simNow, "s").c_str(), m_measuredSpeed);

	ImGui::SameLine();
	if (m_currentFilePath.empty())
		ImGui::TextDisabled("|  File: (nessuno)");
	else
	{
		ImGui::Text("|  File: %s", FileNameOf(m_currentFilePath).c_str());
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%s", m_currentFilePath.c_str());
	}

	const char *message = SimulationMessage(m_simulationOutput.simRes);
	// Sul banco gli avvisi li dà il banco stesso, con parole sue
	if (m_labActive)
		message = nullptr;

	if (message)
	{
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.35f, 1.0f), "|  %s", message);
	}
	else if (m_labActive)
	{
		ImGui::SameLine();
		const ImVec4 color = m_lab->HasWarning() ? ImVec4(1.0f, 0.45f, 0.35f, 1.0f) : ImVec4(1.0f, 0.87f, 0.2f, 1.0f);
		ImGui::TextColored(color, "|  %s", m_lab->StatusText().c_str());
	}
	else if (m_placingType.has_value())
	{
		ImGui::SameLine();
		ImGui::TextColored(ImVec4(1.0f, 0.87f, 0.2f, 1.0f), "|  Posa il componente con un click, Esc o click destro per finire");
	}

	// Zoom, allineato a destra
	char zoomText[24];
	const float zoom = m_labActive ? m_lab->GetZoom() : m_zoom;
	std::snprintf(zoomText, sizeof(zoomText), "Zoom: %d%%", static_cast<int>(std::lround(zoom * 100.0f)));
	ImGui::SameLine(static_cast<float>(m_width) - ImGui::CalcTextSize(zoomText).x - 16.0f);
	ImGui::TextUnformatted(zoomText);

	ImGui::End();
	ImGui::PopStyleVar();
}

// Tensioni dei nodi e correnti dei componenti dell'ultimo passo pubblicato
void CircuitLab::UI::DrawResultsWindow()
{
	if (!m_showResults)
		return;

	ImGui::SetNextWindowPos({ static_cast<float>(m_width) - 300.0f, CanvasTop() + 10.0f }, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({ 280.0f, 360.0f }, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("Risultati", &m_showResults))
	{
		ImGui::End();
		return;
	}

	if (const char *message = SimulationMessage(m_simulationOutput.simRes))
		ImGui::TextWrapped("%s", message);
	else
	{
		// Valori con prefisso SI ("18.16 V", "184.2 mA", "4.3 uA"): std::to_string
		// ne stampava sempre 6 decimali, e ogni valore sotto 1e-6 (o qualche uA)
		// perdeva le cifre significative, mostrando "0.000000".
		ImGui::Text("Risultato: [");
		for (const auto &r : m_simulationOutput.res)
		{
			// "V<n>" = tensione del nodo n, "I(...)" = corrente in una sorgente di tensione
			const char *unit = (!r.first.empty() && r.first[0] == 'I') ? "A" : "V";
			ImGui::Text("%s  %s", r.first.c_str(), FormatEngineering(r.second, unit).c_str());
		}
		ImGui::Text("]");

		// Ordinate per id: currentComp è una unordered_map, il cui ordine di
		// iterazione non ha alcun significato e può cambiare da un output all'altro.
		std::vector<std::pair<int, double>> currents(m_simulationOutput.currentComp.begin(), m_simulationOutput.currentComp.end());
		std::sort(currents.begin(), currents.end());

		ImGui::Text("Correnti: [");
		for (const auto &[compId, current] : currents)
		{
			// Stesso nome del canvas ("R2", "C10"); "comp<id>" solo per un id senza tipo noto
			const std::string prefix = ComponentPrefix(m_onGetComponentTypeById(compId));
			const std::string name = (prefix.empty() ? std::string("comp") : prefix) + std::to_string(compId);
			ImGui::Text("%s  %s", name.c_str(), FormatEngineering(current, "A").c_str());
		}
		ImGui::Text("]");
	}

	ImGui::End();
}

void CircuitLab::UI::DrawPlacementGhost()
{
	if (!m_placingType.has_value())
		return;

	const sf::Vector2i pixel = sf::Mouse::getPosition(m_window);
	if (!IsInCanvas(pixel) || ImGui::GetIO().WantCaptureMouse)
		return;

	// Stessa posizione che avrà il componente una volta posato (vedi PlaceNewComponent)
	const sf::Vector2i pos = WorldPos(pixel);
	ComponentView ghost(0, Vec2(static_cast<float>(pos.x), static_cast<float>(pos.y)), DEFAULT_ROTATION, "", *m_placingType);
	SnapComponentToGrid(ghost);
	ghost.DrawSymbol(m_window, sf::Color(255, 255, 255, 130), WaveFormType::dcWaveForm, false);
}

// Finestra con i dati del componente selezionato (posizione, rotazione, specchio,
// valori, forma d'onda), che si apre sopra al componente: prima stavano in fondo al
// pannello laterale, lontano da ciò che si sta modificando. Se sopra non c'è spazio
// si apre sotto. Chiudendola con la X si deseleziona il componente.
void CircuitLab::UI::DrawComponentPopup()
{
	if (m_selectedComponent.state != SelectionState::componentSelected)
		return;

	ComponentView *view = nullptr;
	for (auto &cw : m_componentViewList)
		if (cw.GetComponentLink() == m_selectedComponent.compId)
		{
			view = &cw;
			break;
		}
	if (!view)
		return;

	const int compId = m_selectedComponent.compId;
	const ComponentDesign &des = view->GetComponentDesign();

	// Ancoraggio: sopra il bordo alto del componente (con un margine per i
	// terminali e le etichette), nel riferimento della finestra (pixel). La vista del
	// canvas ha già lo zoom/pan correnti, quindi il punto segue il componente.
	constexpr float POPUP_MIN_WIDTH = 240.0f;
	constexpr float POPUP_FIELD_WIDTH = 90.0f;
	constexpr float POPUP_MARGIN = 8.0f;
	const float reach = (static_cast<float>(std::max(des.compWidth, des.compHeight)) / 2.0f + des.terminalRadius + 10.0f) * m_zoom;
	const sf::Vector2i center = m_window.mapCoordsToPixel({ view->GetPosition().x, view->GetPosition().y }, m_view);
	const float canvasWidth = CanvasWidth();
	const float halfWidth = m_compPopupWidth / 2.0f;
	const float x = std::clamp(static_cast<float>(center.x), halfWidth, std::max(halfWidth, canvasWidth - halfWidth));
	const bool above = (static_cast<float>(center.y) - reach - m_compPopupHeight - POPUP_MARGIN) >= CanvasTop();
	const float y = above ? static_cast<float>(center.y) - reach - POPUP_MARGIN : static_cast<float>(center.y) + reach + POPUP_MARGIN;

	ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always, ImVec2(0.5f, above ? 1.0f : 0.0f));
	ImGui::SetNextWindowSizeConstraints(ImVec2(POPUP_MIN_WIDTH, 0.0f), ImVec2(FLT_MAX, FLT_MAX));

	// "###" fissa l'identità della finestra: il titolo cambia da componente a componente
	const std::string title = std::string(ComponentPrefix(view->GetComponentType())) + std::to_string(compId) +
		" - " + ComponentDisplayName(view->GetComponentType()) + "###compPopup";
	bool open = true;
	const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
		ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;

	if (ImGui::Begin(title.c_str(), &open, flags))
	{
		m_compPopupHeight = ImGui::GetWindowHeight();
		m_compPopupWidth = ImGui::GetWindowWidth();

		// Larghezza fissa per i campi: con quella di default (65% della finestra) le
		// etichette a destra venivano tagliate, e la finestra, che si adatta al contenuto,
		// non cresceva per mostrarle per intero.
		ImGui::PushItemWidth(POPUP_FIELD_WIDTH);

		// Un id per componente: senza, un campo in modifica resterebbe "attivo" passando
		// a un altro componente con gli stessi nomi di campo.
		ImGui::PushID(compId);

		float posX = view->GetPosition().x;
		float posY = view->GetPosition().y;
		float rot = view->GetRotation();
		bool edited = false;
		ImGui::InputFloat("Posizione X", &posX); if (ImGui::IsItemDeactivatedAfterEdit()) edited = true;
		ImGui::InputFloat("Posizione Y", &posY); if (ImGui::IsItemDeactivatedAfterEdit()) edited = true;
		ImGui::InputFloat("Rotazione", &rot); if (ImGui::IsItemDeactivatedAfterEdit()) edited = true;
		if (edited)
		{
			PushUndo();

			view->SetRotation(rot);
			view->SetPosition(Vec2(posX, posY));
			UpdateLinksForComponent(compId);
		}

		// Specchio: solo per i componenti dove cambia qualcosa (es. base del transistor
		// a destra invece che a sinistra)
		if (view->IsMirrorable())
		{
			bool mirrored = view->IsMirrored();
			if (ImGui::Checkbox("Specchia (F)", &mirrored))
				MirrorComponent(compId);
		}

		DrawComponentValueFields(compId);

		ImGui::PopID();
		ImGui::PopItemWidth();
	}
	ImGui::End();

	// Chiusa con la X: deseleziona il componente
	if (!open)
	{
		m_selectedComponent.Reset();
	}
}

void CircuitLab::UI::DrawComponentValueFields(int compId)
{
	std::map<ComponentValue, double> values = m_onGetComponentValues(compId);
	for (auto &[key, value] : values)
	{
		std::string label(ComponentValueToString(key));

		// Colore del LED e funzione del multimetro sono scelte, non numeri
		if (key == ComponentValue::ledColor || key == ComponentValue::meterMode)
		{
			static const char *const colors[] = { "Rosso", "Giallo", "Verde", "Blu" };
			static const char *const modes[] = { "Tensione (V)", "Corrente (A)" };
			const bool isColor = key == ComponentValue::ledColor;
			int index = static_cast<int>(value);
			if (ImGui::Combo(label.c_str(), &index, isColor ? colors : modes,
				static_cast<int>(isColor ? std::size(colors) : std::size(modes))))
			{
				PushUndo();
				value = index;
				m_onSetComponentValues(compId, values);
			}
			continue;
		}
		// %.6g e non %.6f: con 6 decimali fissi qualunque valore sotto 1e-6
		// (un condensatore da 470 nF, Is = 1e-14 del diodo) si vedeva come
		// "0.000000" pur essendo salvato correttamente nel circuito, e sembrava
		// azzerato. %g passa da solo alla notazione scientifica ("4.7e-07").
		ImGui::InputDouble(label.c_str(), &value, 0.0, 0.0, "%.6g");
		if (ImGui::IsItemDeactivatedAfterEdit())
		{
			PushUndo();
			values.at(key) = value;
			m_onSetComponentValues(compId, values);
		}

		// Per valori piccoli o grandi la notazione scientifica è scomoda da
		// leggere: si affianca la forma con prefisso SI ("= 470 nF", "= 1 kOhm").
		const char *unit = ComponentValueUnit(key);
		if (unit[0] != '\0' && value != 0.0 && (std::abs(value) < 1e-3 || std::abs(value) >= 1e3))
			ImGui::TextDisabled("= %s", FormatEngineering(value, unit).c_str());
	}

	// Combo box waveform — visibile solo per VoltageGenerator
	WaveFormType currentWaveForm = m_onGetWaveFormType(compId);
	if (currentWaveForm != WaveFormType::none)
	{
		const char *waveFormNames[] = { "Continua", "Sinusoide", "Quadra" };
		WaveFormType waveFormValues[] = {
			WaveFormType::dcWaveForm,
			WaveFormType::sineWaveForm,
			WaveFormType::squareWaveForm
		};

		constexpr int waveFormCount = static_cast<int>(std::size(waveFormNames));

		int currentIndex = 0;
		for (int i = 0; i < waveFormCount; i++)
			if (waveFormValues[i] == currentWaveForm)
				currentIndex = i;

		if (ImGui::Combo("Forma d'onda", &currentIndex, waveFormNames, waveFormCount))
		{
			PushUndo();
			m_onSetWaveFormType(compId, waveFormValues[currentIndex]);
		}
	}
}

// Specchia (o ripristina) il componente rispetto all'asse verticale locale. I terminali
// cambiano posto (la base di un transistor passa da sinistra a destra): si riaggancia
// alla griglia come dopo una rotazione e si aggiornano i fili.
void CircuitLab::UI::MirrorComponent(int compId)
{
	for (auto &cw : m_componentViewList)
	{
		if (cw.GetComponentLink() != compId || !cw.IsMirrorable())
			continue;

		PushUndo();
		cw.SetMirrored(!cw.IsMirrored());
		SnapComponentToGrid(cw);
		UpdateLinksForComponent(compId);
		return;
	}
}

void CircuitLab::UI::DrawComponents()
{
	// Disegna ogni componente: simbolo schematico per tipo + cerchi per i terminali + etichetta.
	// Un solo sf::Text per tutto il fotogramma (terminali e componenti): crearne uno per ogni
	// terminale e per ogni componente costava di più del disegno.
	sf::Text label(m_font);
	label.setCharacterSize(12);

	for (const auto &comp : m_componentViewList)
	{
		const ComponentDesign &des = comp.GetComponentDesign();

		// Selezionato = corpo (non terminale) del componente corrente, oppure
		// parte del gruppo scelto col rettangolo (resta evidenziato anche durante
		// il trascinamento in blocco, che non tocca m_selectedComponentIds).
		bool isMultiSelected = std::find(m_selectedComponentIds.begin(), m_selectedComponentIds.end(), comp.GetComponentLink()) != m_selectedComponentIds.end();
		bool isSelected = isMultiSelected ||
			(comp.GetComponentLink() == m_selectedComponent.compId &&
				m_selectedComponent.terminalIndex == -1 &&
				m_selectedComponent.state == SelectionState::componentSelected);
		sf::Color symbolColor = isSelected ? sf::Color::Yellow : sf::Color::White;

		// Una sola lettura (e un solo lock del circuito) per componente e per frame.
		// Per il deviatore switchClosed indica "via 2 attiva" invece di "chiuso"
		// (vedi ChangeoverSwitch::IsSwitchClosed).
		const ComponentDrawState drawState = m_onGetComponentDrawState(
			comp.GetComponentLink(),
			comp.GetComponentType() == ComponentType::voltageGenerator,
			IsToggleableByClick(comp.GetComponentType()));
		const WaveFormType waveForm = drawState.waveForm;
		const bool switchClosed = drawState.switchClosed;

		comp.DrawSymbol(m_window, symbolColor, waveForm, switchClosed, drawState.variant);

		// Disegna i terminali come cerchi blu
		sf::CircleShape term(static_cast<float>(des.terminalRadius));
		term.setFillColor(sf::Color::Blue);
		term.setOrigin({ static_cast<float>(des.terminalRadius), static_cast<float>(des.terminalRadius) });
		const std::vector<int> &terminalsId = drawState.terminalIds;

		int strPosX = 0, strPosY = 0;

		for (int i = 0; i < des.terminalOffset.size(); i++)
		{
			sf::Vector2f rotTerm = GetRotatedTerminalPos(comp, i);

			strPosX = (rotTerm.x >= 0) ? 1 : -1;
			strPosY = (rotTerm.y >= 0) ? 1 : -1;

			term.setPosition({ comp.GetPosition().x + rotTerm.x,comp.GetPosition().y + rotTerm.y });

			// Outline giallo se questo terminale è selezionato
			if (comp.GetComponentLink() == m_selectedComponent.compId &&
				m_selectedComponent.terminalIndex == i &&
				m_selectedComponent.state == SelectionState::terminalSelected)
			{
				term.setOutlineColor(sf::Color::Yellow);
				term.setOutlineThickness(OUTLINE_THICKNESS);
			}

			m_window.draw(term);
			term.setOutlineThickness(0); // Reset per il prossimo terminale

			// Aggiunge il prefisso "+" se questo è il terminale positivo del componente
			std::string termString;
			if (des.isPositiveTerminal == i)
				termString = "+ ";
			termString += std::to_string(terminalsId[i]);
			label.setString(termString);
			label.setOrigin({ 0.0f, 0.0f }); // l'etichetta del componente (sotto) imposta un'origine propria
			label.setPosition({ comp.GetPosition().x + rotTerm.x + strPosX * TEXT_COMPONENT_OFFSET, comp.GetPosition().y + rotTerm.y + strPosY * TEXT_COMPONENT_OFFSET });
			m_window.draw(label);
		}

		// Costruisce l'etichetta del componente nel formato "R3" / "V2" / "G1"
		// usando il prefisso del tipo seguito dall'ID del componente
		std::string compString = ComponentPrefix(comp.GetComponentType());

		compString += std::to_string(comp.GetComponentLink());

		float rot = comp.GetRotation();
		float cosAngle = static_cast<float>(std::cos(rot * std::numbers::pi / 180.0));
		float sinAngle = static_cast<float>(std::sin(rot * std::numbers::pi / 180.0));

		float x = 1.0f;
		float y = 0.0f;
		float x1 = x * cosAngle - y * sinAngle;
		float y1 = x * sinAngle + y * cosAngle;

		// Accanto al nome del multimetro, la sua lettura
		if (comp.GetComponentType() == ComponentType::multimeter &&
			m_simulationOutput.simRes == SimulationResult::success && terminalsId.size() == 2)
		{
			if (drawState.variant == static_cast<int>(MeterMode::voltmeter))
			{
				const auto red = m_simulationOutput.nodeVoltages.find(terminalsId[0]);
				const auto black = m_simulationOutput.nodeVoltages.find(terminalsId[1]);
				if (red != m_simulationOutput.nodeVoltages.end() && black != m_simulationOutput.nodeVoltages.end())
					compString += "  " + FormatEngineering(red->second - black->second, "V");
			}
			else
			{
				const auto current = m_simulationOutput.terminalCurrent.find({ comp.GetComponentLink(), 0 });
				if (current != m_simulationOutput.terminalCurrent.end())
					compString += "  " + FormatEngineering(current->second, "A");
			}
		}

		label.setString(compString);

		sf::FloatRect bound = label.getLocalBounds();
		float originX, originY;

		if (x1 < 0)       originX = bound.size.x;
		else if (x1 == 0) originX = bound.size.x / 2;
		else              originX = 0;

		if (y1 < 0)       originY = bound.size.y;
		else if (y1 == 0) originY = bound.size.y / 2;
		else              originY = 0;

		label.setOrigin({ originX, originY });
		// Lo strumento è un cerchio più largo degli altri simboli: l'etichetta sta un po' più in là
		const float labelOffset = comp.GetComponentType() == ComponentType::multimeter ? TEXT_COMPONENT_OFFSET + 5.0f : TEXT_COMPONENT_OFFSET;
		label.setPosition({ comp.GetPosition().x + x1 * labelOffset, comp.GetPosition().y + y1 * labelOffset });
		m_window.draw(label);

	}
}

namespace {
	// Aggiunge a vertices un cerchio pieno (ventaglio di triangoli). Pallini e nodi sono
	// piccoli e numerosi: disegnarli uno a uno con sf::CircleShape costava una chiamata di
	// disegno (e un'allocazione) ciascuno; così un'intera categoria si disegna in una sola.
	void AppendCircle(sf::VertexArray &vertices, sf::Vector2f center, float radius, sf::Color color)
	{
		constexpr int SEGMENTS = 20;
		static const std::array<sf::Vector2f, SEGMENTS + 1> unitCircle = []
		{
			std::array<sf::Vector2f, SEGMENTS + 1> points;
			for (int i = 0; i <= SEGMENTS; i++)
			{
				const float angle = 2.0f * static_cast<float>(std::numbers::pi) * static_cast<float>(i) / SEGMENTS;
				points[i] = { std::cos(angle), std::sin(angle) };
			}
			return points;
		}();

		for (int i = 0; i < SEGMENTS; i++)
		{
			vertices.append(sf::Vertex{ center, color });
			vertices.append(sf::Vertex{ center + unitCircle[i] * radius, color });
			vertices.append(sf::Vertex{ center + unitCircle[i + 1] * radius, color });
		}
	}
}

void CircuitLab::UI::DrawWires()
{
	// Posizione dei NodeView per id, calcolata una volta: ad ogni filo servirebbe altrimenti
	// una ricerca lineare nella lista
	std::unordered_map<int, sf::Vector2f> nodePositions;
	nodePositions.reserve(m_nodeViewList.size());
	for (const auto &nv : m_nodeViewList)
		nodePositions[nv.id] = ToSf(nv.position);

	// Disegna i fili come linee bianche tra i punti dei terminali collegati (tutti insieme)
	sf::VertexArray lines(sf::PrimitiveType::Lines);
	for (const auto &wire : m_linkViewList)
	{
		const auto end = nodePositions.find(wire.nodeViewId);
		if (end == nodePositions.end())
			throw std::runtime_error("NodeView not found for id: " + std::to_string(wire.nodeViewId));

		const sf::Color color = (m_selectedComponent.state == SelectionState::linkSelected && wire.id == m_selectedComponent.linkId) ? sf::Color::Red : sf::Color::White;
		lines.append(sf::Vertex{ ToSf(wire.startPos), color });
		lines.append(sf::Vertex{ end->second, color });
	}
	m_window.draw(lines);

	if (m_showParticles)
		DrawParticles(nodePositions);
}

// Sul banco la massa non c'è: lo 0 V è il polo negativo della pila. Nello schema lo si indica con
// il suo simbolo, appeso al punto più basso dei fili di quel nodo. È solo un disegno: non è un
// componente, non si seleziona e non si salva, e sparisce se si mette una massa vera.
void CircuitLab::UI::DrawReferenceGround()
{
	if (!m_onGetBatteryReferences)
		return;

	for (const auto &[compId, termIndex] : m_onGetBatteryReferences())
	{
		const int nodeViewId = m_graph.NodeViewIdOfTerminal(compId, termIndex);
		if (nodeViewId == -1)
			continue; // il polo non ha fili

		const NodeView *lowest = nullptr;
		for (const int id : m_graph.CollectGroup(nodeViewId))
		{
			const NodeView *node = m_graph.FindNodeView(id);
			if (node && (!lowest || node->position.y > lowest->position.y ||
				(node->position.y == lowest->position.y && node->position.x < lowest->position.x)))
				lowest = node;
		}
		if (!lowest)
			continue;

		// Il terminale del simbolo sta sopra al suo centro: va sul nodo
		const ComponentView ground(0, Vec2(), 0.0f, "", ComponentType::ground);
		const Vec2i terminal = ground.GetComponentDesign().terminalOffset.front();
		ComponentView symbol(0, lowest->position - Vec2(static_cast<float>(terminal.x), static_cast<float>(terminal.y)),
			0.0f, "", ComponentType::ground);
		symbol.DrawSymbol(m_window, sf::Color::White, WaveFormType::none, false);
	}
}

void CircuitLab::UI::DrawNodes()
{
	// Cerchi verdi; quelli selezionati (singolarmente o nel gruppo scelto col rettangolo, anche
	// durante il trascinamento in blocco che non tocca m_selectedNodeViewIds) hanno prima un
	// cerchio giallo più grande dietro, che fa da contorno.
	sf::VertexArray outlines(sf::PrimitiveType::Triangles);
	sf::VertexArray nodes(sf::PrimitiveType::Triangles);
	for (const auto &nv : m_nodeViewList)
	{
		bool isMultiSelected = std::find(m_selectedNodeViewIds.begin(), m_selectedNodeViewIds.end(), nv.id) != m_selectedNodeViewIds.end();
		if (isMultiSelected || (nv.id == m_selectedComponent.nodeViewId && m_selectedComponent.state == SelectionState::nodeViewSelected))
			AppendCircle(outlines, ToSf(nv.position), NODE_RADIUS + OUTLINE_THICKNESS, sf::Color::Yellow);

		AppendCircle(nodes, ToSf(nv.position), NODE_RADIUS, sf::Color::Green);
	}
	m_window.draw(outlines);
	m_window.draw(nodes);
}

void CircuitLab::UI::DrawParticles(const std::unordered_map<int, sf::Vector2f> &nodePositions)
{
	if (m_linkParticlesList.empty())
		return;

	std::unordered_map<int, const LinkView *> links;
	links.reserve(m_linkViewList.size());
	for (const auto &lv : m_linkViewList)
		links[lv.id] = &lv;

	sf::VertexArray particles(sf::PrimitiveType::Triangles);
	for (const auto &lp : m_linkParticlesList)
	{
		const auto linkIt = links.find(lp.linkViewId);
		if (linkIt == links.end())
			continue;
		const LinkView &lv = *linkIt->second;
		const auto endIt = nodePositions.find(lv.nodeViewId);
		if (endIt == nodePositions.end())
			continue;
		const sf::Vector2f nodeViewPos = endIt->second;

		// Colore in base al segno della corrente su questo filo: distingue a
		// colpo d'occhio il verso, oltre alla direzione di movimento dei pallini
		// (che da sola può essere poco evidente, specialmente con correnti piccole).
		const auto currentIt = m_linkViewCurrentList.find(lp.linkViewId);
		const double current = currentIt != m_linkViewCurrentList.end() ? currentIt->second : 0.0;
		const sf::Color particleColor = (current > PARTICLE_CURRENT_SIGN_EPSILON) ? PARTICLE_COLOR_POSITIVE
			: (current < -PARTICLE_CURRENT_SIGN_EPSILON) ? PARTICLE_COLOR_NEGATIVE
			: PARTICLE_COLOR_NEUTRAL;

		for (int i = 0; i < lp.count; i++)
		{
			const float t_i = std::fmod(lp.offset + static_cast<float>(i) / lp.count, 1.0f);
			const sf::Vector2f pPos{ lv.startPos.x + (nodeViewPos.x - lv.startPos.x) * t_i,
				lv.startPos.y + (nodeViewPos.y - lv.startPos.y) * t_i };
			AppendCircle(particles, pPos, NODE_RADIUS, particleColor);
		}
	}
	m_window.draw(particles);
}

void CircuitLab::UI::DrawOscilloscope()
{
	// Finestra compatta e ridimensionabile: il grafico riempie lo spazio che resta
	// invece di avere un'altezza fissa. Posizione/dimensione iniziali valgono solo
	// la prima volta (poi le ricorda imgui.ini); l'ID "##scope2" è nuovo apposta,
	// così non si eredita la vecchia dimensione, molto più grande, già salvata lì.
	ImGui::SetNextWindowSize(ImVec2(440.0f, 300.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowPos(ImVec2(12.0f, static_cast<float>(m_height) - STATUS_BAR_HEIGHT - 312.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSizeConstraints(ImVec2(400.0f, 180.0f), ImVec2(FLT_MAX, FLT_MAX));
	if (!ImGui::Begin("Oscilloscope##scope2", &m_showOscilloscope))
	{
		ImGui::End();
		return;
	}

	// Snapshot dei canali: aggiornato ogni frame finché non si è congelati, poi
	// resta fermo sull'ultimo dato ricevuto (vedi commento su m_frozenChannels in UI.h).
	// Usato SOLO per il plot: la lista di gestione canali (checkbox/rimozione) sotto
	// continua a leggere i dati live, così restano utilizzabili anche da congelato.
	// Una sola lettura per frame: da non congelati la copia aggiorna lo snapshot e
	// serve anche alla legenda; da congelati serve una lettura live a parte.
	std::vector<OscilloscopeChannel> liveWhileFrozen;
	if (!m_oscFrozen)
		m_frozenChannels = m_onGetOscilloscopeChannels();
	else
		liveWhileFrozen = m_onGetOscilloscopeChannels();
	const std::vector<OscilloscopeChannel> &channels = m_oscFrozen ? liveWhileFrozen : m_frozenChannels;

	// Nodi e componenti disponibili come sorgente di un canale
	std::vector<int> nodeIds;
	for (auto &[id, v] : m_simulationOutput.nodeVoltages)
		nodeIds.push_back(id);
	std::sort(nodeIds.begin(), nodeIds.end());

	std::vector<int> compIds;
	for (auto &[id, v] : m_simulationOutput.currentComp)
		compIds.push_back(id);
	std::sort(compIds.begin(), compIds.end());

	// Clamp degli indici, che restano validi anche se il circuito cambia
	if (!nodeIds.empty())
	{
		m_oscIdA = std::min(m_oscIdA, static_cast<int>(nodeIds.size()) - 1);
		m_oscIdB = std::min(m_oscIdB, static_cast<int>(nodeIds.size()) - 1);
	}
	if (!compIds.empty())
		m_oscCompId = std::min(m_oscCompId, static_cast<int>(compIds.size()) - 1);

	// --- Barra 1: nuovo canale, finestra temporale, sincronizzazione ---
	if (ImGui::Button("+ Canale"))
		ImGui::OpenPopup("##addChannel");

	if (ImGui::BeginPopup("##addChannel"))
	{
		std::vector<std::string> nodeLabels;
		for (int id : nodeIds)
			nodeLabels.push_back("Node " + std::to_string(id));

		// I componenti si mostrano col nome che hanno sul canvas ("R6", "C10", ...)
		std::vector<std::string> compLabels;
		for (int id : compIds)
			compLabels.push_back(std::string(ComponentPrefix(m_onGetComponentTypeById(id))) + std::to_string(id));

		auto labelCombo = [](const char *label, int &index, const std::vector<std::string> &labels)
		{
			if (labels.empty())
				return;
			if (ImGui::BeginCombo(label, labels[index].c_str()))
			{
				for (int i = 0; i < static_cast<int>(labels.size()); i++)
				{
					const bool selected = (i == index);
					if (ImGui::Selectable(labels[i].c_str(), selected))
						index = i;
					if (selected)
						ImGui::SetItemDefaultFocus();
				}
				ImGui::EndCombo();
			}
		};

		ImGui::TextUnformatted("Nuovo canale");
		ImGui::Separator();
		ImGui::SetNextItemWidth(170.0f);

		const char *probeTypeNames[] = {
			"Tensione di nodo", "Tensione differenziale",
			"Corrente di componente", "Corrente di ramo"
		};
		ImGui::Combo("Sonda", &m_oscProbeType, probeTypeNames, static_cast<int>(std::size(probeTypeNames)));
		const ProbeType selectedType = static_cast<ProbeType>(m_oscProbeType);

		ImGui::SetNextItemWidth(170.0f);
		if (selectedType == ProbeType::componentCurrent)
			labelCombo("Componente", m_oscCompId, compLabels);
		else
			labelCombo(selectedType == ProbeType::nodeVoltage ? "Nodo" : "Nodo A", m_oscIdA, nodeLabels);

		if (selectedType == ProbeType::differentialVoltage || selectedType == ProbeType::branchCurrent)
		{
			ImGui::SetNextItemWidth(170.0f);
			labelCombo("Nodo B", m_oscIdB, nodeLabels);
		}

		if (selectedType == ProbeType::branchCurrent)
		{
			ImGui::SetNextItemWidth(170.0f);
			labelCombo("Componente", m_oscCompId, compLabels);
		}

		if (ImGui::Button("Aggiungi"))
		{
			int idA = -1, idB = -1, compId = -1;

			if (selectedType == ProbeType::componentCurrent)
				compId = compIds.empty() ? -1 : compIds[m_oscCompId];
			else
				idA = nodeIds.empty() ? -1 : nodeIds[m_oscIdA];

			if (selectedType == ProbeType::differentialVoltage ||
				selectedType == ProbeType::branchCurrent)
				idB = nodeIds.empty() ? -1 : nodeIds[m_oscIdB];

			if (selectedType == ProbeType::branchCurrent)
				compId = compIds.empty() ? -1 : compIds[m_oscCompId];

			if (idA != -1 || compId != -1)
				m_onAddChannel(selectedType, idA, idB, compId);

			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	ImGui::SameLine();
	ImGui::AlignTextToFramePadding();
	ImGui::TextUnformatted("Finestra");
	ImGui::SameLine();
	ImGui::SetNextItemWidth(80.0f);
	if (ImGui::InputDouble("##window", &m_windowTime, 0.0, 0.0, "%.4g"))
	{
		if (m_windowTime < 0.000001) m_windowTime = 0.000001;
		m_onSetWindowTime(m_windowTime);
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Larghezza della finestra temporale visibile, in secondi");
	ImGui::SameLine();
	ImGui::TextUnformatted("s");

	// Slider accanto alla casella (stessa variabile): si può scrivere il valore oppure
	// trascinarlo. Scala logaritmica, perché la finestra va da microsecondi a secondi.
	// Durante il trascinamento cambia solo la finestra mostrata (anteprima immediata sui
	// campioni già raccolti); al rilascio si comunica il valore all'applicazione, che
	// ricalcola la decimazione e svuota i campioni (a ogni frame del trascinamento
	// l'oscilloscopio resterebbe vuoto). Ctrl+clic sullo slider permette di scrivere.
	ImGui::SameLine();
	ImGui::SetNextItemWidth(100.0f);
	const double windowSliderMin = 1e-5;
	const double windowSliderMax = 10.0;
	ImGui::SliderScalar("##windowSlider", ImGuiDataType_Double, &m_windowTime, &windowSliderMin, &windowSliderMax, "", ImGuiSliderFlags_Logarithmic);
	if (ImGui::IsItemDeactivatedAfterEdit())
	{
		if (m_windowTime < 0.000001) m_windowTime = 0.000001;
		m_onSetWindowTime(m_windowTime);
	}
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Trascina per cambiare la finestra (scala logaritmica, da 10 us a 10 s).\nCtrl+clic per scrivere il valore.");

	ImGui::SameLine();
	if (ImGui::Button("Auto Sync"))
		m_onAutoSync();
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Imposta la finestra a 4 periodi della frequenza piu' alta del circuito");

	// --- Barra 2: opzioni di visualizzazione ---
	// I controlli vanno a capo da soli quando la finestra è stretta: dopo un elemento
	// si resta sulla stessa riga solo se il successivo ci sta ancora. (Non si può
	// guardare GetContentRegionAvail dopo l'elemento: il cursore è già sulla riga
	// dopo e riporta sempre la larghezza intera.)
	const ImGuiStyle &style = ImGui::GetStyle();
	const float rowRight = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
	auto sameLineIfFits = [&](float width)
	{
		if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= rowRight)
			ImGui::SameLine();
	};
	auto checkboxWidth = [&](const char *label)
	{
		return ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize(label).x;
	};
	auto buttonWidth = [&](const char *label)
	{
		return ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f;
	};

	const char *modeNames[] = { "Scorrimento", "Sweep", "X-Y" };
	ImGui::SetNextItemWidth(105.0f);
	ImGui::Combo("##mode", &m_oscMode, modeNames, static_cast<int>(std::size(modeNames)));
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Scorrimento: la traccia cammina nel tempo.\n"
			"Sweep: finestra fissa, la traccia riparte da sinistra e si ridisegna sopra la precedente.\n"
			"X-Y: il primo canale attivo e' l'asse X, il secondo l'asse Y (es. ingresso/uscita\n"
			"di un trigger di Schmitt per vedere l'isteresi). La finestra e' quanta storia si disegna.");

	sameLineIfFits(checkboxWidth("Freeze"));
	ImGui::Checkbox("Freeze", &m_oscFrozen);

	sameLineIfFits(checkboxWidth("Auto Y"));
	ImGui::Checkbox("Auto Y", &m_oscAutoY);
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Adatta l'asse Y ai dati visibili");

	sameLineIfFits(buttonWidth("Fit"));
	if (ImGui::Button("Fit"))
		ImPlot::SetNextAxesToFit();
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Adatta una volta gli assi ai dati");

	sameLineIfFits(checkboxWidth("Misure"));
	ImGui::Checkbox("Misure", &m_oscShowMeasures);

	const char *notationNames[] = { "Assi: Auto", "Assi: Scientifica", "Assi: SI" };
	sameLineIfFits(125.0f);
	ImGui::SetNextItemWidth(125.0f);
	ImGui::Combo("##notation", &m_oscNotation, notationNames, static_cast<int>(std::size(notationNames)));
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Formato dei numeri sugli assi:\n"
			"Auto: quello predefinito di ImPlot.\n"
			"Scientifica: 2.5e-3\n"
			"SI: 2.5 m (con unita': 2.5 ms, 2.5 mV)");

	sameLineIfFits(ImGui::CalcTextSize("(?)").x);
	ImGui::TextDisabled("(?)");
	if (ImGui::IsItemHovered())
		ImGui::SetTooltip("Trascina per spostare, rotellina per zoom.\nL'asse X si puo' spostare/zoomare solo con Freeze attivo.");

	// --- Legenda dei canali: una "pillola" per canale (attiva, nome, rimuovi) ---
	// Le pillole vanno a capo da sole quando non c'è più spazio in riga.
	bool removedChannel = false;
	int activeCount = 0;
	for (int i = 0; i < static_cast<int>(channels.size()); i++)
	{
		const auto &channel = channels[i];
		if (channel.active)
			activeCount++;

		const float chipWidth = ImGui::GetFrameHeight() + style.ItemInnerSpacing.x +
			ImGui::CalcTextSize(channel.label.c_str()).x + style.ItemInnerSpacing.x +
			ImGui::CalcTextSize("x").x + style.FramePadding.x * 2.0f;
		if (i > 0)
			sameLineIfFits(chipWidth);

		const ImVec4 color(channel.channelColor.r, channel.channelColor.g, channel.channelColor.b, 1.0f);

		ImGui::PushID(i);
		ImGui::PushStyleColor(ImGuiCol_CheckMark, color);
		bool active = channel.active;
		if (ImGui::Checkbox("##active", &active))
			m_onSetChannelActive(i, active);
		ImGui::PopStyleColor();

		ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
		ImGui::TextColored(channel.active ? color : ImVec4(0.5f, 0.5f, 0.5f, 1.0f), "%s", channel.label.c_str());

		ImGui::SameLine(0.0f, style.ItemInnerSpacing.x);
		if (ImGui::SmallButton("x"))
		{
			m_onRemoveChannel(i);
			removedChannel = true;
		}
		ImGui::PopID();

		if (removedChannel)
			break;
	}

	// Ricava l'asse X (scorrevole o congelato)
	// xscale = distanza reale tra campioni: ogni campione dista h_sim * decimationFactor secondi simulati
	const double hSim = m_onGetHSim();
	const int decimationFactor = m_onGetDecimationFactor();
	const double xscale = hSim * static_cast<double>(decimationFactor);

	const double fMaxFrame = m_onGetMaxFrequency(); // una sola lettura per frame
	double tMax;
	if (m_oscFrozen)
	{
		// Finestra congelata: riusa l'ultimo tMax calcolato prima del freeze,
		// così sia i limiti dell'asse sia il posizionamento dei campioni restano fermi.
		tMax = m_frozenTMax;
	}
	else
	{
		// Asse X scorrevole, aggiornato ogni frame
		tMax = m_onGetSimulationTime();
		double fMax = fMaxFrame;

		// Trigger matematico — allinea tMin al multiplo del periodo
		if (fMax > 0.0)
		{
			double T = 1.0 / fMax;
			// Trova il multiplo intero di T più vicino a tMax - windowTime
			double tMinRaw = tMax - m_windowTime;
			double tMin = std::floor(tMinRaw / T) * T;
			tMax = tMin + m_windowTime;
		}

		m_frozenTMax = tMax;
	}

	const double tMin = tMax - m_windowTime;

	// Altezza riservata alla tabella delle misure (se attiva): il grafico prende
	// tutto il resto della finestra, con un minimo per restare leggibile.
	const bool xyMode = (m_oscMode == OSC_MODE_XY);
	float measuresHeight = 0.0f;
	if (m_oscShowMeasures && !xyMode)
	{
		const int rows = std::max(1, activeCount) + 1; // + riga di intestazione
		measuresHeight = rows * (ImGui::GetTextLineHeight() + style.CellPadding.y * 2.0f) + style.ItemSpacing.y;
	}
	const float plotHeight = std::max(80.0f, ImGui::GetContentRegionAvail().y - measuresHeight);

	std::vector<ChannelMeasure> measures;

	// Sweep: la passata dura sweepLength >= finestra, sempre multiplo del periodo
	// della frequenza massima del circuito (senza sorgenti AC, semplicemente la
	// finestra). Ogni passata parte a un multiplo di sweepLength: così un segnale
	// periodico riparte sempre alla stessa fase, come con un trigger, e i tratti
	// tra "finestra" e "sweepLength" restano vuoti (il tempo di ritorno del raggio).
	const bool sweepMode = (m_oscMode == OSC_MODE_SWEEP);
	double sweepLength = m_windowTime;
	if (sweepMode)
	{
		const double fMaxSweep = fMaxFrame;
		if (fMaxSweep > 0.0)
		{
			const double period = 1.0 / fMaxSweep;
			sweepLength = std::max(period, std::ceil(m_windowTime / period - 1e-9) * period);
		}
	}

	if (xyMode)
	{
		// Canali attivi (l'attivo si legge dalla lista live, i dati dallo snapshot,
		// come per gli altri modi)
		std::vector<int> activeIdx;
		for (int i = 0; i < static_cast<int>(m_frozenChannels.size()) && i < static_cast<int>(channels.size()); i++)
			if (channels[i].active && !m_frozenChannels[i].samples.empty())
				activeIdx.push_back(i);

		if (activeIdx.size() < 2)
		{
			ImGui::TextDisabled("X-Y: servono due canali attivi (il primo e' l'asse X, il secondo l'asse Y).");
		}
		else if (!removedChannel && ImPlot::BeginPlot("##oscilloscopeXY", ImVec2(-1, plotHeight), ImPlotFlags_NoLegend))
		{
			const OscilloscopeChannel &chX = m_frozenChannels[activeIdx[0]];
			const OscilloscopeChannel &chY = m_frozenChannels[activeIdx[1]];
			auto unitOf = [](const OscilloscopeChannel &ch)
			{
				return (ch.type == ProbeType::nodeVoltage || ch.type == ProbeType::differentialVoltage) ? "V" : "A";
			};
			const std::string xName = chX.label + " (" + unitOf(chX) + ")";
			const std::string yName = chY.label + " (" + unitOf(chY) + ")";

			// Entrambi gli assi seguono i dati (Auto Y vale per tutti e due). Senza RangeFit: con
			// quel flag ciascun asse si adatta solo ai punti che cadono nell'intervallo dell'altro, e
			// due assi che si restringono a vicenda restano bloccati sulla porzione di curva vista nei
			// primi istanti (es. solo la meta' "ingresso alto" della curva di un inverter).
			const ImPlotAxisFlags fitFlags = m_oscAutoY ? ImPlotAxisFlags_AutoFit : ImPlotAxisFlags_None;
			ImPlot::SetupAxes(xName.c_str(), yName.c_str(), fitFlags, fitFlags);

			AxisNotation xNotation{ 0, unitOf(chX) }, yNotation{ 0, unitOf(chY) };
			if (m_oscNotation != OSC_NOTATION_AUTO)
			{
				xNotation.notation = yNotation.notation = (m_oscNotation == OSC_NOTATION_SCIENTIFIC) ? 1 : 2;
				ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisTick, &xNotation);
				ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisTick, &yNotation);
			}
			ImPlot::SetupAxisLimits(ImAxis_X1, -15, 15, ImPlotCond_Once);
			ImPlot::SetupAxisLimits(ImAxis_Y1, -15, 15, ImPlotCond_Once);

			// Gli ultimi campioni dei due canali, allineati dalla fine: vengono
			// scritti insieme da SampleChannels, quindi l'ultimo è lo stesso istante
			// anche se un canale è stato aggiunto più tardi dell'altro.
			const int windowSamples = std::max(1, static_cast<int>(std::floor(m_windowTime / xscale)) + 1);
			const int n = std::min({ static_cast<int>(chX.samples.size()), static_cast<int>(chY.samples.size()), windowSamples });
			std::vector<double> xs(chX.samples.end() - n, chX.samples.end());
			std::vector<double> ys(chY.samples.end() - n, chY.samples.end());

			ImPlotSpec spec;
			spec.LineColor = ImVec4(chY.channelColor.r, chY.channelColor.g, chY.channelColor.b, 1.0f);
			ImPlot::PlotLine("##xy", xs.data(), ys.data(), n, spec);
			ImPlot::EndPlot();
		}
	}

	// Legenda già mostrata sopra: quella interna di ImPlot sarebbe un doppione.
	if (!xyMode && !removedChannel && ImPlot::BeginPlot("##oscilloscope", ImVec2(-1, plotHeight), ImPlotFlags_NoLegend))
	{
		// Auto Y: l'asse segue i dati visibili (RangeFit = solo quelli nella finestra X)
		const ImPlotAxisFlags yFlags = m_oscAutoY ? (ImPlotAxisFlags_AutoFit | ImPlotAxisFlags_RangeFit) : ImPlotAxisFlags_None;
		ImPlot::SetupAxes("t (s)", nullptr, ImPlotAxisFlags_None, yFlags);

		// Formato dei numeri sugli assi. Il formattatore vale anche per le etichette
		// che compaiono passando il mouse sul grafico. AxisNotation vive fino a
		// EndPlot, che è quando ImPlot lo usa. Con "Auto" non si imposta nulla:
		// ImPlot riparte dal proprio formato ad ogni frame.
		AxisNotation xNotation{ 0, "s" }, yNotation{ 0, "" };
		if (m_oscNotation != OSC_NOTATION_AUTO)
		{
			// L'unità dell'asse Y è nota solo se tutti i canali attivi sono dello
			// stesso tipo (tensioni o correnti); altrimenti si mostra il solo prefisso.
			bool anyVoltage = false, anyCurrent = false;
			for (const auto &ch : channels)
			{
				if (!ch.active)
					continue;
				if (ch.type == ProbeType::nodeVoltage || ch.type == ProbeType::differentialVoltage)
					anyVoltage = true;
				else
					anyCurrent = true;
			}
			yNotation.unit = (anyVoltage && !anyCurrent) ? "V" : (anyCurrent && !anyVoltage) ? "A" : "";

			xNotation.notation = yNotation.notation = (m_oscNotation == OSC_NOTATION_SCIENTIFIC) ? 1 : 2;
			ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisTick, &xNotation);
			ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisTick, &yNotation);
		}

		// ImPlotCond_Always per aggiornare l'asse ogni frame.
		// Quando l'oscilloscopio è congelato (m_oscFrozen), NON si forzano i limiti
		// dell'asse X ad ogni frame: così ImPlot mantiene l'ultimo stato (compreso
		// pan/zoom manuale dell'utente), esattamente come già fa per l'asse Y sotto.
		// In sweep l'asse X è fisso: sempre [0, finestra], la traccia si sposta dentro.
		if (!m_oscFrozen)
		{
			if (sweepMode)
				ImPlot::SetupAxisLimits(ImAxis_X1, 0.0, m_windowTime, ImPlotCond_Always);
			else
				ImPlot::SetupAxisLimits(ImAxis_X1, tMin, tMax, ImPlotCond_Always);
		}
		ImPlot::SetupAxisLimits(ImAxis_Y1, -15, 15, ImPlotCond_Once);

		std::vector<std::pair<int, std::vector<double>>> plotted; // (indice canale, campioni) per le misure
		for (int i = 0; i < static_cast<int>(m_frozenChannels.size()); i++)
		{
			const auto &channel = m_frozenChannels[i];

			// L'active flag va letto dalla lista live (channels), non dallo snapshot:
			// così accendere/spegnere un canale ha effetto immediato anche da congelato.
			bool active = (i < static_cast<int>(channels.size())) ? channels[i].active : channel.active;
			if (!active || channel.samples.empty())
				continue;

			ImPlotSpec spec;
			spec.LineColor = ImVec4(
				channel.channelColor.r,
				channel.channelColor.g,
				channel.channelColor.b,
				1.0f);

			// Copia del deque in un vector<double> (ImPlot vuole un array contiguo)
			std::vector<double> samples(
				channel.samples.begin(),
				channel.samples.end());

			int count = static_cast<int>(samples.size());

			// L'indice nell'ID tiene distinti due canali con lo stesso nome
			const std::string plotLabel = channel.label + "##" + std::to_string(i);

			if (!sweepMode)
			{
				// Ogni campione va disegnato al suo istante reale (ricavato da
				// lastSampleTime, copiato insieme ai dati), non appoggiando l'ultimo
				// al bordo destro della finestra: con il trigger tMax è allineato al
				// periodo e resta indietro rispetto all'ultimo campione di una quantità
				// che cambia ad ogni frame. Appoggiandovi la traccia, questa saltava di
				// fase ad ogni frame (più onde sovrapposte), tanto più quanto più
				// tempo simulato passava fra due frame.
				const double xstart = channel.lastSampleTime - (count - 1) * xscale;
				ImPlot::PlotLine(plotLabel.c_str(),
					samples.data(),
					count,
					xscale,
					xstart,
					spec);
			}
			else
			{
				// Asse dei tempi ricavato dai campioni stessi: il campione i è a
				// t0 + i*xscale, con t0 ricavato dal tempo dell'ultimo campione
				// (copiato insieme ai dati, quindi coerente con essi).
				const double tLast = channel.lastSampleTime;
				const double t0 = tLast - (count - 1) * xscale;

				// La passata corrente parte all'ultimo multiplo di sweepLength;
				// cursorX è la posizione del "raggio" dentro la finestra.
				const double curStart = std::floor(tLast / sweepLength) * sweepLength;
				const double cursorX = tLast - curStart;
				const double prevStart = curStart - sweepLength;

				// Primo campione della passata corrente (0 se la storia non arriva
				// fin lì: si disegna solo ciò che c'è)
				const int curFirst = std::clamp(static_cast<int>(std::ceil((curStart - t0) / xscale - 1e-9)), 0, count);

				// Residuo della passata precedente: solo a destra del raggio, e attenuato,
				// così il nuovo tracciato lo "cancella" avanzando. Va disegnato PRIMA
				// della traccia corrente, che così resta sopra.
				if (cursorX < m_windowTime)
				{
					const int prevFirst = std::max(0, static_cast<int>(std::ceil((prevStart + cursorX - t0) / xscale - 1e-9)));
					const int prevLast = std::min(curFirst - 1, static_cast<int>(std::floor((prevStart + m_windowTime - t0) / xscale + 1e-9)));
					if (prevLast >= prevFirst)
					{
						ImPlotSpec dimSpec = spec;
						dimSpec.LineColor.w = 0.35f;
						ImPlot::PlotLine((plotLabel + "prev").c_str(),
							samples.data() + prevFirst,
							prevLast - prevFirst + 1,
							xscale,
							t0 + prevFirst * xscale - prevStart,
							dimSpec);
					}
				}

				// Passata corrente: dal suo inizio fino al raggio (o alla fine della
				// finestra, se il raggio è nel tratto di ritorno)
				if (curFirst < count)
				{
					const double xstart = t0 + curFirst * xscale - curStart;
					const int visible = static_cast<int>(std::floor((m_windowTime - xstart) / xscale + 1e-9)) + 1;
					const int n = std::min(count - curFirst, visible);
					if (n > 0)
						ImPlot::PlotLine(plotLabel.c_str(),
							samples.data() + curFirst,
							n,
							xscale,
							xstart,
							spec);
				}
			}

			if (m_oscShowMeasures)
				plotted.emplace_back(i, std::move(samples));
		}

		// Misure sui campioni oggi visibili (dopo i PlotLine i limiti sono definitivi)
		if (m_oscShowMeasures)
		{
			const ImPlotRect limits = ImPlot::GetPlotLimits();
			for (const auto &[index, samples] : plotted)
			{
				const auto &channel = m_frozenChannels[index];
				const int count = static_cast<int>(samples.size());

				int first, last;
				if (sweepMode)
				{
					// In sweep la parte disegnata cambia a ogni passata e il "raggio" si
					// sposta: si misura sull'ultima finestra di campioni, uguale in
					// ampiezza a quella che si vedrebbe in modalità scorrimento.
					const int windowSamples = std::max(1, static_cast<int>(std::floor(m_windowTime / xscale)) + 1);
					last = count - 1;
					first = std::max(0, count - windowSamples);
				}
				else
				{
					const double xstart = channel.lastSampleTime - (count - 1) * xscale;
					first = static_cast<int>(std::ceil((limits.X.Min - xstart) / xscale));
					last = static_cast<int>(std::floor((limits.X.Max - xstart) / xscale));
					first = std::clamp(first, 0, count - 1);
					last = std::clamp(last, 0, count - 1);
				}
				if (last < first)
					continue;

				double lo = samples[first], hi = samples[first], sum = 0.0, sumSquares = 0.0;
				for (int k = first; k <= last; k++)
				{
					lo = std::min(lo, samples[k]);
					hi = std::max(hi, samples[k]);
					sum += samples[k];
					sumSquares += samples[k] * samples[k];
				}
				const int n = last - first + 1;

				ChannelMeasure m;
				m.label = channel.label;
				m.color = ImVec4(channel.channelColor.r, channel.channelColor.g, channel.channelColor.b, 1.0f);
				m.unit = (channel.type == ProbeType::nodeVoltage || channel.type == ProbeType::differentialVoltage) ? "V" : "A";
				m.peakToPeak = hi - lo;
				m.mean = sum / n;
				m.rms = std::sqrt(sumSquares / n);
				m.frequency = EstimateFrequency(samples, first, last, xscale, m.mean, m.peakToPeak);
				measures.push_back(std::move(m));
			}
		}

		ImPlot::EndPlot();
	}

	// --- Tabella delle misure (in X-Y non ha senso: non c'è un asse dei tempi) ---
	if (m_oscShowMeasures && !xyMode)
	{
		if (ImGui::BeginTable("##measures", 5, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings))
		{
			ImGui::TableSetupColumn("Canale");
			ImGui::TableSetupColumn("Vpp");
			ImGui::TableSetupColumn("Media");
			ImGui::TableSetupColumn("RMS");
			ImGui::TableSetupColumn("Freq.");
			ImGui::TableHeadersRow();

			for (const ChannelMeasure &m : measures)
			{
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(0);
				ImGui::TextColored(m.color, "%s", m.label.c_str());
				ImGui::TableSetColumnIndex(1);
				ImGui::TextUnformatted(FormatEngineering(m.peakToPeak, m.unit).c_str());
				ImGui::TableSetColumnIndex(2);
				ImGui::TextUnformatted(FormatEngineering(m.mean, m.unit).c_str());
				ImGui::TableSetColumnIndex(3);
				ImGui::TextUnformatted(FormatEngineering(m.rms, m.unit).c_str());
				ImGui::TableSetColumnIndex(4);
				ImGui::TextUnformatted(m.frequency > 0.0 ? FormatEngineering(m.frequency, "Hz").c_str() : "-");
			}
			ImGui::EndTable();
		}
	}

	ImGui::End();
}

std::string_view CircuitLab::UI::ComponentValueToString(CircuitLab::ComponentValue value)
{
	switch (value)
	{
	case ComponentValue::resistance: return "Resistenza";
	case ComponentValue::voltage:    return "Tensione";
	case ComponentValue::amplitude:  return "Ampiezza";
	case ComponentValue::frequency:  return "Frequenza";
	case ComponentValue::phase:      return "Fase";
	case ComponentValue::capacitance: return "Capacita'";
	case ComponentValue::inductance: return "Induttanza";
	case ComponentValue::saturationCurrent: return "Corr. saturazione (Is)";
	case ComponentValue::emissionCoefficient: return "Coeff. emissione (n)";
	case ComponentValue::primaryInductance: return "Induttanza primario (L1)";
	case ComponentValue::secondaryInductance: return "Induttanza secondario (L2)";
	case ComponentValue::couplingCoefficient: return "Accoppiamento (k)";
	case ComponentValue::forwardCurrentGain: return "Guadagno (BF)";
	case ComponentValue::thresholdVoltage: return "Soglia (Vth)";
	case ComponentValue::transconductance: return "Transconduttanza (K, A/V^2)";
	case ComponentValue::internalResistance: return "Resistenza interna";
	case ComponentValue::ledColor: return "Colore";
	case ComponentValue::nominalVoltage: return "Tensione nominale";
	case ComponentValue::nominalPower: return "Potenza nominale";
	case ComponentValue::meterMode: return "Misura";
	default:                         return "Sconosciuto";
	}
}

float CircuitLab::UI::PointToStraightDistance(const sf::Vector2f &A, const sf::Vector2f &B, const sf::Vector2f &P)
{
	Vec2 AB(A.x - B.x, A.y - B.y);
	Vec2 AP(A.x - P.x, A.y - P.y);
	float dot = AB.x * AP.y - AP.x * AB.y;
	float distAB = std::sqrt((A.x - B.x) * (A.x - B.x) + (A.y - B.y) * (A.y - B.y));
	return std::abs(dot) / distAB;
}

void CircuitLab::UI::CreateLinkViewCurrentList()
{
	m_linkViewCurrentList.clear();

	// 1) Correnti dei tap: lookup diretto per componente, come prima. I tratti
	// di bus (sourceNodeViewId != -1, compIdA == -1) vengono saltati qui: la
	// loro corrente si calcola per accumulo al punto 2.
	for (const auto &lv : m_linkViewList)
	{
		if (lv.sourceNodeViewId != -1)
			continue;

		// Corrente che entra nel componente da questo terminale (la calcola Application per ogni tipo):
		// il verso del filo e' l'opposto. Un componente senza voce (la massa) vale 0: la sua corrente
		// si ricava al punto 2 dal bilancio del nodo.
		const auto it = m_simulationOutput.terminalCurrent.find({ lv.compIdA, lv.termIndexA });
		m_linkViewCurrentList[lv.id] = (it != m_simulationOutput.terminalCurrent.end()) ? -it->second : 0.0;
	}

	// 2) Correnti dei tratti di bus: ogni filo tra due terminali è un tratto di bus
	// tra i loro NodeView, e un nodo elettrico è rappresentato da più NodeView
	// collegati così. La corrente su ciascun tratto si ottiene per accumulo KCL:
	// quanto entra nel sottoalbero "dall'altra parte" deve uscire tutto da questo
	// filo. Nessuna ambiguità: il grafo dei tratti di bus di uno stesso nodo è
	// sempre un albero (collegare due elementi già nello stesso nodo è rifiutato,
	// vedi ConnectSelections), mai un ciclo di fili ideali paralleli.
	// Ricerca per id in tempo costante: la visita sotto cerca un NodeView per ogni vertice e un
	// filo per ogni id di ogni NodeView, e con le liste lineari il costo cresceva col quadrato
	// del numero di fili.
	std::unordered_map<int, const NodeView *> nodeViewById;
	std::unordered_map<int, const LinkView *> linkViewById;
	nodeViewById.reserve(m_nodeViewList.size());
	linkViewById.reserve(m_linkViewList.size());
	for (const auto &nv : m_nodeViewList)
		nodeViewById.emplace(nv.id, &nv);
	for (const auto &lv : m_linkViewList)
		linkViewById.emplace(lv.id, &lv);

	std::set<int> visited;
	for (const auto &startNv : m_nodeViewList)
	{
		if (visited.count(startNv.id)) continue;

		// BFS seguendo solo i tratti di bus: raccoglie tutti i NodeView del
		// gruppo e tutti i tap link al loro interno (i tap restano fuori
		// dall'albero: contribuiscono solo come "iniezione di corrente" nel
		// vertice a cui appartengono).
		std::vector<int> groupNodeViewIds;
		std::vector<const LinkView *> groupTapLinks;
		std::vector<const LinkView *> groupBusEdges;

		std::vector<int> queue{ startNv.id };
		visited.insert(startNv.id);
		while (!queue.empty())
		{
			int currentId = queue.back();
			queue.pop_back();
			groupNodeViewIds.push_back(currentId);

			const NodeView &nv = *nodeViewById.at(currentId);
			for (int lvId : nv.linkViewIds)
			{
				const auto lvIt = linkViewById.find(lvId);
				if (lvIt == linkViewById.end()) continue;
				const LinkView &lv = *lvIt->second;

				if (lv.sourceNodeViewId == -1)
				{
					if (lv.nodeViewId == currentId)
						groupTapLinks.push_back(&lv);
				}
				else
				{
					groupBusEdges.push_back(&lv);
					int neighborId = (lv.sourceNodeViewId == currentId) ? lv.nodeViewId : lv.sourceNodeViewId;
					if (!visited.count(neighborId))
					{
						visited.insert(neighborId);
						queue.push_back(neighborId);
					}
				}
			}
		}

		if (groupNodeViewIds.size() <= 1)
			continue; // Nessun tratto di bus qui: niente da accumulare.

		// Ogni tratto di bus compare due volte (registrato su entrambi gli
		// estremi): deduplica per id.
		std::sort(groupBusEdges.begin(), groupBusEdges.end(),
			[](const LinkView *a, const LinkView *b) { return a->id < b->id; });
		groupBusEdges.erase(std::unique(groupBusEdges.begin(), groupBusEdges.end(),
			[](const LinkView *a, const LinkView *b) { return a->id == b->id; }),
			groupBusEdges.end());

		if (groupTapLinks.empty())
			continue; // Nessun tap nel gruppo: nessuna corrente da propagare.

		// Un Ground ha un solo terminale e non compare tra le correnti di ramo: il
		// suo tap vale 0 (punto 1), ma la corrente che scarica a massa esiste. Senza
		// contarla il bilancio KCL del gruppo non chiude e i fili verso massa
		// mostrerebbero 0. La si ricava come l'opposto della somma degli altri tap
		// (con più masse nello stesso gruppo, che non si può ripartire, va alla prima).
		{
			const LinkView *groundTap = nullptr;
			double othersSum = 0.0;
			for (const auto *tap : groupTapLinks)
			{
				if (m_onGetComponentTypeById(tap->compIdA) == ComponentType::ground)
				{
					if (!groundTap)
						groundTap = tap;
				}
				else
					othersSum += m_linkViewCurrentList[tap->id];
			}
			if (groundTap)
				m_linkViewCurrentList[groundTap->id] = -othersSum;
		}

		// Corrente netta iniettata in ciascun NodeView dai propri tap (già
		// calcolate al punto 1; positiva = dal terminale VERSO il NodeView).
		std::map<int, double> netAtNode;
		for (int id : groupNodeViewIds) netAtNode[id] = 0.0;
		for (const auto *tap : groupTapLinks)
			netAtNode[tap->nodeViewId] += m_linkViewCurrentList[tap->id];

		// Adiacenza per la camminata sull'albero.
		std::map<int, std::vector<std::pair<int, const LinkView *>>> adj;
		for (const auto *edge : groupBusEdges)
		{
			adj[edge->sourceNodeViewId].push_back({ edge->nodeViewId, edge });
			adj[edge->nodeViewId].push_back({ edge->sourceNodeViewId, edge });
		}

		// DFS post-order, radice arbitraria (il primo vertice del gruppo): il
		// risultato per ogni tratto non dipende dalla scelta della radice.
		std::function<double(int, int)> accumulate = [&](int nodeId, int parentId) -> double
		{
			double sum = netAtNode[nodeId];
			for (auto &[neighborId, edge] : adj[nodeId])
			{
				if (neighborId == parentId) continue;
				double childSum = accumulate(neighborId, nodeId);
				// childSum = corrente netta che entra nel sottoalbero di neighborId
				// dai suoi tap: deve uscirne tutta attraverso questo filo, quindi
				// la corrente fisica scorre da neighborId (figlio) verso nodeId
				// (genitore) con intensità childSum. Il segno memorizzato segue la
				// stessa convenzione dei tap: positivo = da sourceNodeViewId verso
				// nodeViewId di QUESTO specifico filo.
				m_linkViewCurrentList[edge->id] =
					(edge->sourceNodeViewId == nodeId) ? -childSum : childSum;
				sum += childSum;
			}
			return sum;
		};
		accumulate(groupNodeViewIds.front(), -1);
	}
}

void CircuitLab::UI::CreateLinkParticlesList()
{
	m_linkParticlesList.clear();
	for (const auto &lv : m_linkViewList)
	{
		sf::Vector2f nodeViewPos = GetNodeviewPositionByNodeViewId(lv.nodeViewId);
		LinkParticles newLinkParticles;
		float linkLength = std::sqrt(((nodeViewPos.x - lv.startPos.x) * (nodeViewPos.x - lv.startPos.x)) + ((nodeViewPos.y - lv.startPos.y) * (nodeViewPos.y - lv.startPos.y)));
		newLinkParticles.linkViewId = lv.id;
		newLinkParticles.offset = 0.0f;
		newLinkParticles.count = static_cast<int>(linkLength / (PARTICLE_SIZE * PARTICLE_SPACING_FACTOR));
		m_linkParticlesList.emplace_back(newLinkParticles);
	}
}

void CircuitLab::UI::UpdateParticles(float dt)
{
	for (auto &lp : m_linkParticlesList)
	{
		// Riporta l'avanzamento in [0,1) con x - floor(x), non fmod(x + 1, 1): fmod
		// mantiene il segno del dividendo, quindi con uno spostamento negativo più
		// grande di 1 (corrente istantanea molto alta, es. un trasformatore con
		// accoppiamento vicino a 1 collegato senza resistenza in serie, che nel primo
		// passo di simulazione può dare una corrente enorme prima che il transitorio
		// si stabilizzi) il "+1" di sicurezza non basta e offset resta negativo. Un
		// singolo offset negativo fa disegnare quel frame di particelle estrapolate
		// all'indietro, ben oltre l'inizio del filo — il pallino "fuori dal circuito"
		// notato ogni tanto vicino a un generatore appena avviata la simulazione.
		// x - floor(x) è invece corretto per qualunque x, positivo o negativo.
		float x = lp.offset + static_cast<float>(m_linkViewCurrentList[lp.linkViewId]) * dt * PARTICLE_SPEED_SCALE * m_particleSpeed;
		lp.offset = x - std::floor(x);
	}
}

sf::Vector2f CircuitLab::UI::GetNodeviewPositionByNodeViewId(int nodeViewId)
{
	for (const auto &nv : m_nodeViewList)
		if (nv.id == nodeViewId)
			return ToSf(nv.position);

	throw std::runtime_error("NodeView not found for id: " + std::to_string(nodeViewId));
}

void CircuitLab::UI::UpdateLinksForNodeView(int nodeViewId, sf::Vector2f newPos)
{
	m_graph.SetNodeViewPosition(nodeViewId, FromSf(newPos));
}

// Inizializza la finestra SFML e ImGui-SFML.
// Lancia un'eccezione se ImGui o il font non riescono ad inizializzarsi.
CircuitLab::UI::UI(unsigned int width, unsigned int height, const std::string &title) :
	m_width{ width },
	m_height{ height },
	m_title{ title },
	m_showOscilloscope{ false },
	m_windowTime{ 1.0 },
	m_hSimIndex{ static_cast<int>(DEFAULT_TIMESTEP_INDEX) },
	m_simSpeedIndex{ static_cast<int>(DEFAULT_SPEED_INDEX) },
	m_window{ sf::VideoMode({ m_width, m_height }), m_title }
{
	if (!ImGui::SFML::Init(m_window))
		throw std::runtime_error("Impossibile inizializzare ImGui-SFML");

	// Senza limite il rendering girava a migliaia di FPS: un core sprecato e,
	// peggio, migliaia di acquisizioni al secondo del mutex del circuito in
	// concorrenza col thread di simulazione, che ne veniva rallentato.
	m_window.setFramerateLimit(60);

	// Sotto questa soglia l'altezza del canvas (finestra meno barre) diventerebbe troppo
	// piccola o, essendo unsigned il resto dei calcoli, negativa. Vedi HandleResize.
	m_window.setMinimumSize(sf::Vector2u{ 640u, 420u });

	ImPlot::CreateContext();
	// Un po' di margine sopra e sotto quando l'asse Y si adatta ai dati: senza, una traccia costante
	// (una tensione continua, un livello logico) cade esattamente sul bordo del grafico e non si vede
	ImPlot::GetStyle().FitPadding = ImVec2(0.0f, 0.08f);

	if (!m_font.openFromFile("JetBrainsMono-Regular.ttf"))
		throw std::runtime_error("Impossibile caricare il font");

	m_view = sf::View(sf::FloatRect({ 0.0f, 0.0f }, { CanvasWidth(), CanvasHeight() }));
	// Il viewport serve già prima del primo Render (WorldPos/mapPixelToCoords
	// lo usano per convertire il mouse), quindi si imposta qui e non solo là.
	UpdateCanvasView();

	BuildPaletteIcons();
	CreateLabView();
}

sf::Vector2i CircuitLab::UI::WorldPos(sf::Vector2i pixelPos) const
{
	sf::Vector2f world = m_window.mapPixelToCoords(pixelPos, m_view);
	return sf::Vector2i(static_cast<int>(std::lround(world.x)), static_cast<int>(std::lround(world.y)));
}

// Chiamato quando l'utente ridimensiona la finestra trascinandone il bordo
// (vedi HandleEvents, sf::Event::Resized). Le barre mantengono la loro altezza in
// pixel; il canvas prende tutto lo spazio restante e ne mostra di più (o di
// meno), non la stessa porzione ingrandita: si aggiorna la SIZE della vista (in
// unità mondo, secondo lo zoom corrente) esattamente come fa ResetZoom, ma
// senza toccare centro o zoom, così la parte di circuito già inquadrata resta
// dov'era. m_window.setMinimumSize (vedi costruttore) garantisce che
// il canvas non abbia mai dimensioni negative.
void CircuitLab::UI::HandleResize(unsigned int newWidth, unsigned int newHeight)
{
	m_width = newWidth;
	m_height = newHeight;

	UpdateCanvasView();
}

void CircuitLab::UI::UpdateCanvasView()
{
	const float height = CanvasHeight();
	m_view.setSize(sf::Vector2f(CanvasWidth(), height) / m_zoom);
	m_view.setViewport(sf::FloatRect({ 0.f, CanvasTop() / static_cast<float>(m_height) }, { 1.f, height / static_cast<float>(m_height) }));
}

bool CircuitLab::UI::IsInCanvas(sf::Vector2i pixelPos) const
{
	return pixelPos.x >= 0 && pixelPos.x < static_cast<int>(m_width) &&
		static_cast<float>(pixelPos.y) >= CanvasTop() && static_cast<float>(pixelPos.y) < CanvasTop() + CanvasHeight();
}

void CircuitLab::UI::ResetZoom()
{
	m_zoom = 1.0f;
	UpdateCanvasView();
	m_view.setCenter(m_view.getSize() / 2.0f);
}

sf::Vector2f CircuitLab::UI::SnapToGrid(sf::Vector2f p) const
{
	if (!m_snapToGrid)
		return p;

	const float g = static_cast<float>(m_gridSize);
	return { std::round(p.x / g) * g, std::round(p.y / g) * g };
}

// Aggancia il componente in modo che sia il suo PRIMO TERMINALE (non il centro)
// a cadere su un nodo della griglia: sono i terminali a cui si attaccano i fili,
// quindi è lì che l'allineamento si vede. Il centro viene traslato della stessa
// quantità. Con rotazioni multiple di 90° tutti gli altri terminali cadono a loro
// volta sulla griglia (finché il passo divide la distanza tra i terminali).
void CircuitLab::UI::SnapComponentToGrid(ComponentView &cw)
{
	if (!m_snapToGrid || cw.GetComponentDesign().terminalOffset.empty())
		return;

	const sf::Vector2f rot = GetRotatedTerminalPos(cw, 0);
	const sf::Vector2f term = SnapToGrid({ cw.GetPosition().x + rot.x, cw.GetPosition().y + rot.y });
	cw.SetPosition(Vec2(term.x - rot.x, term.y - rot.y));
}

void CircuitLab::UI::DrawGrid()
{
	const sf::Vector2f half = m_view.getSize() / 2.0f;
	const sf::Vector2f minP = m_view.getCenter() - half;
	const sf::Vector2f maxP = m_view.getCenter() + half;

	// Se a schermo le linee sarebbero troppo fitte (zoom molto indietro) si
	// raddoppia il passo finché tornano leggibili, invece di sfumare in un grigio piatto.
	float step = static_cast<float>(m_gridSize);
	while (step * m_zoom < GRID_MIN_SCREEN_SPACING)
		step *= 2.0f;

	const sf::Color minor(255, 255, 255, 22);
	const sf::Color major(255, 255, 255, 48);

	sf::VertexArray lines(sf::PrimitiveType::Lines);

	const int firstX = static_cast<int>(std::floor(minP.x / step));
	const int lastX = static_cast<int>(std::ceil(maxP.x / step));
	for (int i = firstX; i <= lastX; i++)
	{
		const sf::Color &c = (i % GRID_MAJOR_EVERY == 0) ? major : minor;
		lines.append(sf::Vertex{ { i * step, minP.y }, c });
		lines.append(sf::Vertex{ { i * step, maxP.y }, c });
	}

	const int firstY = static_cast<int>(std::floor(minP.y / step));
	const int lastY = static_cast<int>(std::ceil(maxP.y / step));
	for (int i = firstY; i <= lastY; i++)
	{
		const sf::Color &c = (i % GRID_MAJOR_EVERY == 0) ? major : minor;
		lines.append(sf::Vertex{ { minP.x, i * step }, c });
		lines.append(sf::Vertex{ { maxP.x, i * step }, c });
	}

	m_window.draw(lines);
}

void CircuitLab::UI::DrawSelectionRect()
{
	if (!m_selectingRect)
		return;

	const sf::Vector2f rectMin(std::min(m_selectionRectStart.x, m_selectionRectCurrent.x), std::min(m_selectionRectStart.y, m_selectionRectCurrent.y));
	const sf::Vector2f rectMax(std::max(m_selectionRectStart.x, m_selectionRectCurrent.x), std::max(m_selectionRectStart.y, m_selectionRectCurrent.y));

	sf::RectangleShape rect(rectMax - rectMin);
	rect.setPosition(rectMin);
	rect.setFillColor(sf::Color(100, 150, 255, 40));
	rect.setOutlineColor(sf::Color(100, 150, 255, 200));
	rect.setOutlineThickness(1.0f / m_zoom);
	m_window.draw(rect);
}

// Shutdown di ImGui-SFML alla distruzione della UI
CircuitLab::UI::~UI()
{
	ImPlot::DestroyContext();
	ImGui::SFML::Shutdown();
}

void CircuitLab::UI::AddViewComponent(int compId, const std::string &name, ComponentType type, Vec2 position, float rotation, bool mirrored,
	const std::optional<Vec2> &benchPosition)
{
	m_componentViewList.emplace_back(ComponentView(compId, position, rotation, name, type, mirrored));
	m_componentViewList.back().SetBenchPosition(benchPosition);
}

int CircuitLab::UI::AddViewLink(int comp1, int term1, int nodeViewId)
{
	NodeView nv = GetNodeViewById(nodeViewId);
	LinkView newLink = GetLinkCoords(comp1, term1, nv);
	m_linkViewList.emplace_back(newLink);
	return newLink.id;
}

// Crea un tratto di bus (NodeView -> NodeView, nessun componente coinvolto), vedi
// WireGraph::AddBusEdge. Il caricamento da file sovrascrive comunque la lista dei fili di
// ogni hub al passo 6 di IOManager::LoadFromFile.
int CircuitLab::UI::AddBusLinkView(int sourceNodeViewId, int targetNodeViewId)
{
	return m_graph.AddBusEdge(sourceNodeViewId, targetNodeViewId);
}

int CircuitLab::UI::AddNodeView(int nodeId, Vec2 position, int anchorCompId, int anchorTermIndex, bool attached)
{
	// Un NodeView agganciato sta per definizione sul suo terminale: lo si
	// riallinea alla posizione attuale invece di fidarsi di quella salvata, che
	// nei file vecchi può essere quella di quando il terminale era disegnato
	// altrove (vedi GetRotatedTerminalPos). Le viste dei componenti sono già state
	// create a questo punto del caricamento (IOManager::Deserialize, passo 2).
	if (attached && anchorCompId != -1)
	{
		const std::vector<sf::Vector2f> terminals = GetTerminalPositionbyCompId(anchorCompId);
		if (anchorTermIndex >= 0 && anchorTermIndex < static_cast<int>(terminals.size()))
			position = FromSf(terminals[anchorTermIndex]);
	}
	return m_graph.AddNodeView(nodeId, position, anchorCompId, anchorTermIndex, attached);
}

void CircuitLab::UI::FreeTerminals(const std::vector<TerminalRef> &terminals)
{
	if (!m_onFreeTerminal)
		return;
	for (const auto &[compId, termIndex] : terminals)
		m_onFreeTerminal(compId, termIndex);
}

void CircuitLab::UI::DetachSurvivingGroupsFromGround(const std::vector<TerminalRef> &candidates)
{
	if (!m_onDetachFromGround)
		return;

	std::set<int> doneGroups; // un gruppo va trattato una volta sola (chiave: il suo id più basso)
	for (const auto &[compId, termIndex] : candidates)
	{
		const int nvId = m_graph.NodeViewIdOfTerminal(compId, termIndex);
		if (nvId == -1)
			continue; // rimasto solo: è già stato liberato

		const std::set<int> group = m_graph.CollectGroup(nvId);
		if (!doneGroups.insert(*group.begin()).second)
			continue;

		// Un altro Ground nello stesso gruppo: resta a massa, non c'è nulla da fare
		const std::vector<TerminalRef> terminals = m_graph.TerminalsInGroup(nvId);
		bool stillGrounded = false;
		for (const auto &terminal : terminals)
			if (m_onGetComponentTypeById(terminal.first) == ComponentType::ground)
				stillGrounded = true;

		if (!stillGrounded)
			m_onDetachFromGround(terminals);
	}
}

void CircuitLab::UI::ConnectSelections(const SelectedComponent &first, const SelectedComponent &second)
{
	// Spinto qui, prima di ogni controllo di validità, perché la funzione ha
	// due percorsi di mutazione indipendenti più sotto (il collegamento nel
	// Circuit via m_onCreateLink, e la topologia visiva via resolve()/
	// AddBusEdge) e un singolo punto sicuro per entrambi deve precederli tutti.
	// Un secondo click che finisce rifiutato (stesso elemento, nodi già uniti,
	// ...) spinge comunque una voce che si annulla su sé stessa: innocuo.
	PushUndo();

	// NodeView che rappresenta il gruppo (il nodo elettrico) di un elemento
	// selezionato, -1 se non ne ha ancora uno (un terminale mai collegato) o
	// se l'elemento non esiste più.
	auto groupNodeView = [this](const SelectedComponent &sel) -> int
	{
		switch (sel.state)
		{
		case SelectionState::terminalSelected:
			return m_graph.NodeViewIdOfTerminal(sel.compId, sel.terminalIndex);
		case SelectionState::nodeViewSelected:
			return m_graph.FindNodeView(sel.nodeViewId) ? sel.nodeViewId : -1;
		case SelectionState::linkSelected:
		{
			const LinkView *lv = m_graph.FindLinkView(sel.linkId);
			if (!lv)
				return -1;
			// un tratto di bus ha due estremi, ma sono nello stesso gruppo; un tap
			// (filo di un NodeView staccato) porta al suo NodeView
			return lv->sourceNodeViewId != -1 ? lv->sourceNodeViewId : lv->nodeViewId;
		}
		default:
			return -1;
		}
	};

	// Lo stesso elemento cliccato due volte
	if (first.state == second.state &&
		((first.state == SelectionState::terminalSelected && first.compId == second.compId && first.terminalIndex == second.terminalIndex) ||
			(first.state == SelectionState::linkSelected && first.linkId == second.linkId) ||
			(first.state == SelectionState::nodeViewSelected && first.nodeViewId == second.nodeViewId)))
		return;

	const int groupA = groupNodeView(first);
	const int groupB = groupNodeView(second);

	// Un elemento che non esiste più (es. un filo sparito tra i due click)
	if ((first.state != SelectionState::terminalSelected && groupA == -1) ||
		(second.state != SelectionState::terminalSelected && groupB == -1))
		return;

	// Già nello stesso nodo elettrico: un secondo filo tra i due formerebbe un
	// ciclo, e per un ciclo di fili ideali le correnti sono indeterminate.
	if (groupA != -1 && groupB != -1 && m_graph.SameGroup(groupA, groupB))
		return;

	// Un terminale per ciascun lato con cui avvisare il Circuit: il terminale stesso,
	// o un qualunque terminale collegato al gruppo. Un gruppo ancora vuoto (un nodo
	// libero senza nessun componente) non ne ha: il collegamento resta puramente
	// visivo finché non arriva un secondo terminale, come un componente appena
	// piazzato e non ancora collegato.
	auto representativeTap = [this](const SelectedComponent &sel, int group) -> TerminalRef
	{
		if (sel.state == SelectionState::terminalSelected)
			return { sel.compId, sel.terminalIndex };
		return group == -1 ? TerminalRef{ -1, -1 } : m_graph.FindRealTapInGroup(group);
	};
	const TerminalRef tapA = representativeTap(first, groupA);
	const TerminalRef tapB = representativeTap(second, groupB);

	if (tapA.first != -1 && tapB.first != -1)
	{
		if (tapA.first == tapB.first)
			return; // due terminali dello stesso componente non si collegano

		// Due terminali già sullo stesso nodo elettrico (o a massa entrambi) non si collegano
		if (first.state == SelectionState::terminalSelected && second.state == SelectionState::terminalSelected)
		{
			const int nodeIdA = m_onGetCompTerminalId(tapA.first)[tapA.second];
			const int nodeIdB = m_onGetCompTerminalId(tapB.first)[tapB.second];
			if (nodeIdA == nodeIdB && nodeIdA != -1)
				return;
		}

		// Il Circuit decide per primo: se rifiuta, non si disegna nulla
		if (!m_onCreateLink(tapA.first, tapA.second, tapB.first, tapB.second))
			return;
	}

	// Ogni lato diventa un NodeView: quello del terminale (creato se manca), il nodo
	// scelto, oppure un nodo libero nuovo sul filo nel punto cliccato.
	auto resolve = [this](const SelectedComponent &sel) -> int
	{
		switch (sel.state)
		{
		case SelectionState::terminalSelected:
		{
			const std::vector<sf::Vector2f> terminals = GetTerminalPositionbyCompId(sel.compId);
			if (sel.terminalIndex < 0 || sel.terminalIndex >= static_cast<int>(terminals.size()))
				return -1;
			return m_graph.EnsureTerminalNodeView(sel.compId, sel.terminalIndex, FromSf(terminals[sel.terminalIndex]));
		}
		case SelectionState::nodeViewSelected:
			return sel.nodeViewId;
		case SelectionState::linkSelected:
		{
			const LinkView *lv = m_graph.FindLinkView(sel.linkId);
			if (!lv)
				return -1;
			if (lv->sourceNodeViewId == -1)
				return lv->nodeViewId; // filo di un NodeView staccato: ci si collega a quel nodo
			return m_graph.InsertNodeOnBusEdge(sel.linkId, sel.clickPos);
		}
		default:
			return -1;
		}
	};

	const int nodeA = resolve(first);
	const int nodeB = resolve(second);
	if (nodeA == -1 || nodeB == -1 || nodeA == nodeB || m_graph.SameGroup(nodeA, nodeB))
		return;

	m_graph.AddBusEdge(nodeA, nodeB);
}

void CircuitLab::UI::Clear()
{
	m_componentViewList.clear();
	m_graph.Clear();

	m_selectedComponent.Reset();
	m_selectedComponent.clickPos = Vec2(0.0f, 0.0f);

	m_selectedComponentIds.clear();
	m_selectedNodeViewIds.clear();
	m_selectingRect = false;

	if (m_lab)
		m_lab->Reset();
}


void CircuitLab::UI::Render()
{
	sf::Time dt = m_deltaClock.restart();
	// --- Aggiornamento ImGui ---
	ImGui::SFML::Update(m_window, dt);

	// La barra dei menu fissa l'altezza da cui parte il canvas; il viewport serve poi già alle
	// finestre ImGui che si ancorano a punti del canvas (vedi DrawComponentPopup, che converte
	// coordinate mondo in pixel con m_view)
	LeaveBenchIfNeeded();
	DrawMainMenuBar();
	UpdateCanvasView();

	DrawToolbar();
	DrawStatusBar();
	DrawExampleWindow();
	DrawBenchRefusal();

	if (m_labActive)
	{
		// Sul banco niente finestre dei risultati e oscilloscopio: restano nello schema
		m_lab->SetCanvas(sf::FloatRect({ 0.0f, CanvasTop() }, { CanvasWidth(), CanvasHeight() }), { m_width, m_height });
		m_lab->DrawGui();
		m_window.clear(BACKGROUND_COLOR);
		m_lab->Draw(m_window);
		m_window.setView(sf::View(sf::FloatRect({ 0.0f, 0.0f }, { static_cast<float>(m_width), static_cast<float>(m_height) })));
		ImGui::SFML::Render(m_window);
		m_window.display();
		ProcessPendingFileAction();
		return;
	}

	DrawResultsWindow();
	if (m_showOscilloscope)
		DrawOscilloscope();
	DrawComponentPopup();

	// --- Rendering canvas ---
	m_window.clear(BACKGROUND_COLOR);

	m_window.setView(m_view);

	if (m_showGrid)
		DrawGrid();

	DrawComponents();

	DrawReferenceGround();

	DrawNodes();

	DrawPlacementGhost();

	// I pallini avanzano solo mentre la simulazione è effettivamente in esecuzione:
	// altrimenti continuavano a muoversi anche a simulazione in pausa/stop, dando
	// l'impressione (falsa) che il circuito stesse ancora facendo qualcosa.
	if (m_onGetSimulationStatus && m_onGetSimulationStatus() == SimulationStatus::running)
		UpdateParticles(dt.asSeconds());

	DrawWires();

	DrawSelectionRect();

	m_window.setView(sf::View(sf::FloatRect({ 0.0f, 0.0f }, { static_cast<float>(m_width), static_cast<float>(m_height) })));

	// Render ImGui sopra il canvas
	ImGui::SFML::Render(m_window);
	m_window.display();

	ProcessPendingFileAction();
}

// Esegue l'azione su file richiesta durante il frame. Le finestre di scelta file sono
// bloccanti (e modali rispetto alla finestra dell'app): chiamarle dal pulsante, in mezzo
// ai widget ImGui, lascerebbe il frame a metà con lo stato del mouse "premuto"; qui il
// frame è già finito.
void CircuitLab::UI::ProcessPendingFileAction()
{
	if (const CircuitExample *example = m_pendingExample)
	{
		m_pendingExample = nullptr;
		LoadExample(*example);
	}

	const FileAction action = m_pendingFileAction;
	m_pendingFileAction = FileAction::none;
	if (action == FileAction::none)
		return;

	void *owner = reinterpret_cast<void *>(m_window.getNativeHandle());
	const std::string directory = DirectoryOf(m_currentFilePath);

	switch (action)
	{
	case FileAction::open:
		if (const auto path = FileDialog::OpenCircuit(owner, directory))
		{
			// Se il file non è un circuito resta tutto com'era, file corrente compreso: altrimenti
			// il "Salva" successivo sovrascriverebbe il file sbagliato appena scelto
			if (m_onLoad(*path))
			{
				m_currentFilePath = *path;
				m_openExample = nullptr;
			}
		}
		break;

	case FileAction::saveAs:
	{
		const std::string suggested = m_currentFilePath.empty() ? std::string("circuito.json") : FileNameOf(m_currentFilePath);
		if (const auto path = FileDialog::SaveCircuit(owner, directory, suggested))
		{
			m_onSave(*path);
			m_currentFilePath = *path;
		}
		break;
	}

	case FileAction::save:
		m_onSave(m_currentFilePath);
		break;

	case FileAction::none:
		break;
	}
}

void CircuitLab::UI::LoadExample(const CircuitExample &example)
{
	m_placingType.reset();
	m_onSetSimulationStatus(SimulationStatus::stopped);
	if (!m_onLoad(example.path))
		return;
	m_schemaTiming.reset(); // l'esempio porta passo e velocità suoi

	// Nessun file corrente: "Salva" chiede dove, invece di sovrascrivere l'esempio
	m_currentFilePath.clear();
	m_openExample = &example;

	// Impostazioni di simulazione. L'indice serve ai menu, che mostrano la voce scelta. Il passo
	// di tempo per ultimo: riporta lo stato a t = 0 (e al punto di lavoro DC, se richiesto).
	m_startFromDc = example.startFromDc;
	m_onSetStartFromDc(m_startFromDc);
	for (std::size_t i = 0; i < SPEED_COUNT; i++)
		if (SPEEDS[i].multiplier == example.speed)
		{
			m_simSpeedIndex = static_cast<int>(i);
			m_onSetSimSpeed(SPEEDS[i].multiplier);
		}
	for (std::size_t i = 0; i < TIMESTEP_COUNT; i++)
		if (TIMESTEPS[i].seconds == example.timestep)
		{
			m_hSimIndex = static_cast<int>(i);
			m_onSetHSim(TIMESTEPS[i].seconds);
		}

	// Oscilloscopio: le sonde dell'esempio indicano terminali, i canali vogliono i nodi
	m_windowTime = example.windowTime;
	m_onSetWindowTime(m_windowTime);
	m_oscMode = example.scopeXY ? OSC_MODE_XY : OSC_MODE_ROLLING;
	m_oscFrozen = false;
	m_oscAutoY = true;
	for (const ExampleProbe &probe : example.probes)
	{
		switch (probe.type)
		{
		case ExampleProbe::Type::voltage:
			m_onAddChannel(ProbeType::nodeVoltage, m_onGetCompTerminalId(probe.component).at(probe.terminal), -1, -1);
			break;
		case ExampleProbe::Type::differential:
			m_onAddChannel(ProbeType::differentialVoltage, m_onGetCompTerminalId(probe.component).at(probe.terminal),
				m_onGetCompTerminalId(probe.component2).at(probe.terminal2), -1);
			break;
		case ExampleProbe::Type::current:
			m_onAddChannel(ProbeType::componentCurrent, -1, -1, probe.component);
			break;
		}
	}
	m_showOscilloscope = !example.probes.empty();

	// Un montaggio per il banco si apre lì, con il banco inquadrato dall'inizio
	if (example.bench)
	{
		SetLabActive(true);
		m_lab->Reset();
		m_lab->ResetZoom();
	}

	// Gli esempi sono disegnati nell'angolo in alto a sinistra della vista iniziale
	ResetZoom();
	m_onSetSimulationStatus(SimulationStatus::running);
}

// Spiegazione dell'esempio aperto: cosa fa il circuito e cosa provare
void CircuitLab::UI::DrawExampleWindow()
{
	if (!m_openExample)
		return;

	// Sul banco in alto, accanto al cassetto, dove non copre gli avvisi; nello schema in basso,
	// a destra della posizione iniziale dell'oscilloscopio. Sono due finestre distinte, ognuna
	// con la sua posizione
	ImGuiWindowFlags flags = ImGuiWindowFlags_NoFocusOnAppearing;
	if (m_labActive)
	{
		ImGui::SetNextWindowPos({ Lab::LabView::DRAWER_WIDTH + 12.0f, CanvasTop() + 10.0f }, ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSizeConstraints({ 340.0f, 0.0f }, { 340.0f, FLT_MAX });
		flags |= ImGuiWindowFlags_AlwaysAutoResize;
	}
	else
	{
		ImGui::SetNextWindowPos({ 464.0f, static_cast<float>(m_height) - STATUS_BAR_HEIGHT - 162.0f }, ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowSize({ 500.0f, 150.0f }, ImGuiCond_FirstUseEver);
	}

	bool open = true;
	// "###" fissa l'identità della finestra: il titolo cambia da un esempio all'altro
	const char *id = m_labActive ? "###benchExample" : "###example";
	if (ImGui::Begin((m_openExample->title + id).c_str(), &open, flags))
		ImGui::TextWrapped("%s", m_openExample->description.c_str());
	ImGui::End();

	if (!open)
		m_openExample = nullptr;
}
