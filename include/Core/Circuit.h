#pragma once
#include <functional>
#include <map>
#include <vector>
#include <Eigen/Dense>
#include <memory>
#include "Components/Component.h"

namespace CircuitLab {

	// Rappresenta un collegamento tra due terminali di due componenti.
	// Usato per ricostruire le connessioni dopo la rimozione di un componente.
	struct Link {
		int compId1, termIndex1;  // Primo componente e indice del suo terminale
		int compId2, termIndex2;  // Secondo componente e indice del suo terminale
	};

	// Conduttanza verso massa aggiunta a ogni nodo nell'analisi del punto di lavoro DC
	inline constexpr double DC_NODE_SHUNT_CONDUCTANCE = 1e-12;

	// Conduttanza con cui, in modalità banco, si fissa a 0 V un punto di ogni parte del circuito
	// senza massa (vedi Circuit::SetBenchMode). È l'unico collegamento di quella parte verso lo
	// zero, quindi non vi scorre corrente e il valore non influisce sui risultati.
	inline constexpr double BENCH_REFERENCE_CONDUCTANCE = 1.0;

	// Rappresenta il circuito elettrico nel suo insieme.
	// Si occupa di gestire la collezione di componenti, costruire
	// la matrice MNA (A) e il vettore (b), e gestire le connessioni tra terminali.
	// Usa lazy evaluation: la matrice viene ricalcolata solo se il circuito
	// è stato modificato (flag m_isDirty).
	class Circuit {
	public:
		using fnOnFactorize = std::function<void(const Eigen::MatrixXd &matrix)>;
	private:
		std::vector<std::unique_ptr<Component>> m_components; // Componenti del circuito
		Eigen::MatrixXd m_circuitMatrix;  // Matrice A del sistema MNA
		Eigen::VectorXd m_circuitVector;  // Vettore b del sistema MNA
		std::map<int, int> m_nodesMap;         // nodeId -> indice nella matrice
		std::map<int, int> m_voltageSourceMap; // componentId -> indice riga extra (per sorgenti di tensione)
		// Le due mappe sopra lette al contrario (indice di riga -> nodeId / componentId, -1 dove
		// non c'è), ricostruite insieme a loro: servono a GetNodesFromIndex/GetCurrentFromIndex,
		// chiamate per ogni riga ad ogni step che costruisce l'output
		std::vector<int> m_indexToNode;
		std::vector<int> m_indexToSource;
		std::vector<Link> m_links;             // Lista dei collegamenti tra terminali
		int m_nextNodeId;  // Prossimo ID disponibile per i nodi
		int m_nextComponentId = 1; // Prossimo ID disponibile per i componenti (vedi AddComponent)
		bool m_isDirty;    // true se il circuito è stato modificato e va ricalcolato
		// Analisi del punto di lavoro DC (vedi SetDcAnalysis): matrice e vettore si costruiscono
		// con il modello a regime invece che con quello del passo di integrazione
		bool m_dcAnalysis = false;
		bool m_benchMode = false;      // vedi SetBenchMode
		double m_h;        // Passo di simulazione corrente, passato a StampMatrix
		                   // (i componenti con modello companion, es. condensatori, ne dipendono)

		fnOnFactorize m_onFactorize;

		// Costruisce le mappe nodi/sorgenti e restituisce la dimensione della matrice MNA
		int ComputeNodes();


		// Porta al nodo `to` tutti i terminali che sono sul nodo `from` (da > 0: massa e
		// terminali liberi non si rinumerano)
		void RenameNode(int from, int to);

		// Controlla se il collegamento esiste già nella lista dei link (in entrambe le direzioni)
		bool IsDuplicate(Link newLink) const;

		// Ricalcola i nodeId di tutti i terminali a partire dalla sola lista dei link (la stessa che
		// si salva su file). Un nodo che sopravvive conserva il suo numero: le sonde
		// dell'oscilloscopio indicano i nodi per numero.
		void RebuildNodes();

		// Modalità banco: dà un nodo proprio ai terminali liberi e un riferimento a 0 V alle parti
		// del circuito che non toccano la massa
		void AssignNodesToFreeTerminals();
		void StampBenchReferences();
		// Le parti del circuito non collegate tra loro e, per ognuna che non tocca la massa, il
		// punto da tenere a 0 V. indexOf dà l'indice (da 0 a ground - 1) del nodo di un terminale,
		// ground per massa e terminali liberi. Restituisce gli indici scelti; in source il terminale
		// negativo del generatore che lo ha dato, se ce n'è uno
		std::vector<int> ChooseReferences(const std::function<int(const Terminal &)> &indexOf, int ground,
			std::vector<std::pair<int, int>> *source = nullptr) const;
		// Un circuito con una pila o un generatore e nessuna massa (montato sul banco) si simula
		// anche fuori dalla modalità banco, prendendo come 0 V il loro polo negativo
		bool NeedsBatteryReference() const;

	public:
		Circuit();

		// Getter: GetCircuitMatrix() è lazy (ricalcola solo se m_isDirty).
		// GetCircuitVector() NON è lazy: restituisce l'ultimo vettore calcolato da
		// ComputeVector(ctx), che va chiamato esplicitamente ad ogni step di simulazione
		// (il vettore dipende dal tempo, la matrice no).
		const Eigen::MatrixXd &GetCircuitMatrix();
		const Eigen::VectorXd &GetCircuitVector();

		// Restituisce un puntatore al componente con l'ID dato (nullptr se non trovato)
		Component *GetComponentById(int compId);
		const Component *GetComponentById(int compId) const;

		// Aggiunge un componente al circuito e restituisce il suo ID
		int AddComponent(std::unique_ptr<Component> comp);

		// Rimuove un componente dal circuito e ricostruisce le connessioni rimaste
		void RemoveComponent(int compId);

		// Scollega un solo terminale dal suo nodo: torna "libero" (nodeId -1) e
		// spariscono i link che lo riguardano. La UI lo chiama quando toglie il
		// filo di un terminale rimasto senza controparte (es. dopo aver cancellato
		// l'altro componente): serve a distinguere un terminale davvero libero da
		// uno ancora a massa tramite un altro Ground, cosa che il Circuit da solo
		// non può sapere (tutte le masse condividono il nodo 0).
		void FreeTerminal(int compId, int termIndex);

		// Toglie dalla massa un gruppo di terminali collegati tra loro: quelli tra
		// terminals che oggi sono a massa (nodo 0) restano collegati TRA LORO su un
		// nodo nuovo, senza più la massa (un solo terminale: diventa libero). La UI lo
		// chiama quando cancella un Ground e restano dei terminali che il disegno
		// mostra ancora uniti: senza questo tornerebbero a -1 uno per uno, e
		// ricollegando una nuova massa se ne collegherebbe uno solo.
		void DetachFromGround(const std::vector<std::pair<int, int>> &terminals);

		// Segnala che il circuito è stato modificato e va ricalcolato
		void InvalidateCircuit() { m_isDirty = true; }
		bool IsDirty() const { return m_isDirty; }

		// Passa all'analisi del punto di lavoro DC (on) o torna al modello transitorio (off).
		// Cambia il modello stampato, quindi invalida la matrice: ComputeMatrix/ComputeVector
		// costruiscono il sistema DC (condensatori aperti, induttori in corto, generatori al
		// valore continuo, un piccolo shunt a massa su ogni nodo perché uno collegato solo a
		// condensatori non resti senza riferimento). Lo spazio delle incognite è lo STESSO del
		// transitorio, quindi il vettore soluzione è direttamente il punto di partenza di
		// Newton per il primo passo. Vedi SolveOperatingPoint.
		void SetDcAnalysis(bool on) { if (on != m_dcAnalysis) { m_dcAnalysis = on; InvalidateCircuit(); } }

		// Imposta lo stato dinamico di ogni componente (tensione dei condensatori, corrente
		// degli induttori...) a quello del punto di lavoro DC x, appena risolto. Presuppone che
		// la mappa dei nodi sia quella con cui x è stato calcolato.
		void ApplyDcState(const Eigen::VectorXd &x);

		// Imposta il passo di simulazione usato dallo Stamp statico (StampMatrix).
		// Invalida il circuito se il valore cambia, perché la conduttanza equivalente
		// dei componenti companion (es. condensatori) dipende da h.
		void SetTimestep(double h) { if (h != m_h) { m_h = h; InvalidateCircuit(); } }

		bool IsCircuitEmpty() const { return m_components.empty(); }

		// True se almeno un componente è non lineare (es. un diodo): in quel caso
		// la matrice A cambia ad ogni iterazione e non basta la fattorizzazione cachata.
		bool HasNonlinearComponents() const;

		// Aggiunge a A e B il modello companion di tutti i componenti non lineari,
		// linearizzati attorno alla soluzione x. A e B vanno passati già inizializzati
		// con la parte lineare (copie di GetCircuitMatrix()/GetCircuitVector()).
		// Restituisce true se almeno un componente ha limitato la propria tensione.
		bool StampNonlinear(Eigen::MatrixXd &A, Eigen::VectorXd &B, const Eigen::VectorXd &x) const;

		// True se tutti i componenti non lineari sono coerenti con la soluzione x
		// (vedi Component::HasConverged). Va chiamato dopo aver risolto con
		// la linearizzazione stampata da StampNonlinear.
		bool NonlinearConverged(const Eigen::VectorXd &x) const;

		// Restituisce true se il circuito contiene solo componenti ground
		// (caso degenere: nessun nodo attivo nella matrice MNA)
		bool CircuitHasOnlyGround() const;

		// Restituisce true se il circuito ha un ramo aperto: un terminale mai
		// collegato a nulla (nodeId == -1), oppure un nodo "reale" a cui è
		// attaccato un solo terminale (es. rimasto orfano dopo aver cancellato
		// l'unica altra cosa che vi era collegata). In entrambi i casi non c'è
		// un percorso di ritorno per la corrente e i valori calcolati per quel
		// ramo non avrebbero senso elettrico.
		bool HasFloatingTerminal() const;

		// Collega due terminali di due componenti, propagando il nodeId a tutti
		// i terminali già connessi allo stesso nodo.
		// Il parametro addLink controlla se il collegamento va aggiunto alla lista dei link
		// (false quando si ricostruiscono le connessioni dopo una rimozione).
		// Restituisce false se il collegamento non è valido o è duplicato.
		bool ConnectTerminals(int comp1Id, int termComp1, int comp2Id, int termComp2, bool addLink = true);

		// Toglie il collegamento diretto tra due terminali (stacca un cavetto): restano sullo stesso
		// nodo solo se lo sono ancora per un'altra strada. false se quel collegamento non c'è.
		bool DisconnectTerminals(int comp1Id, int termComp1, int comp2Id, int termComp2);

		// Ridefinisce chi è collegato a chi tra i terminali elencati ({componente, terminale}): quelli
		// di uno stesso gruppo restano uniti, gruppi diversi si separano, un gruppo di uno torna
		// libero. I gruppi devono comprendere tutti i terminali dei nodi toccati.
		void RegroupTerminals(const std::vector<std::vector<std::pair<int, int>>> &groups);

		// Modalità banco di laboratorio: il circuito si simula com'è, anche incompleto. Un terminale
		// libero è un punto aperto (non va a massa e non ferma la simulazione) e non serve una massa:
		// ogni parte senza ha come 0 V il polo negativo di un suo generatore, se ne ha uno.
		void SetBenchMode(bool on);
		// Senza massa, con una pila o un generatore: i terminali {componente, indice} presi come 0 V (il polo
		// negativo di un generatore per ogni parte del circuito). Vuoto se c'è la massa
		std::vector<std::pair<int, int>> GetBatteryReferences() const;
		bool IsBenchMode() const { return m_benchMode; }

		// Ricalcola matrice e vettore MNA se il circuito è dirty
		void ComputeMatrix();
		void ComputeVector(const StampContext &ctx);


		void Clear();

		// Azzera lo stato dinamico di ogni componente (vedi Component::ResetDynamicState)
		// senza toccare topologia o valori — usato quando cambia il timestep di
		// simulazione (vedi UI::SetOnSetHSim).
		void ResetDynamicState();

		// Restituisce la lista dei nodeId dei terminali del componente dato
		std::vector<int> GetNodesIdFromComponentId(int compId) const;

		// Dato un indice nella matrice, restituisce il nodeId corrispondente (-1 se non trovato)
		int GetNodesFromIndex(int index) const;

		// Inverso di GetNodesFromIndex: dato un nodeId, restituisce l'indice nella matrice
		int GetIndexFromNodes(int nodeId) const;

		// Come GetIndexFromNodes ma senza eccezioni: false se il nodo non ha una riga in matrice
		bool TryGetIndexFromNodes(int nodeId, int &index) const;

		// Dato un indice nella matrice, restituisce il componentId della sorgente di tensione (-1 se non trovato)
		int GetCurrentFromIndex(int index) const;

		// Restituisce la lista dei componenti (usata da IOManager per la serializzazione)
		const std::vector<std::unique_ptr<Component>> &GetComponentsVector() const &{ return m_components; }

		// Restituisce la lista dei link tra terminali (usata da IOManager per la serializzazione)
		const std::vector<Link> &GetLinksVector() const { return m_links; }

		std::map<ComponentValue, double> GetComponentValues(int compId) const;
		void SetComponentValues(int compId, const std::map<ComponentValue, double> &values);

		// Inverte lo stato aperto/chiuso di uno Switch (no-op sugli altri tipi,
		// vedi Component::ToggleSwitch). Invalida il circuito perché la
		// conduttanza cambia e la matrice va ristampata.
		void ToggleSwitch(int compId);

		void SetOnFactorize(const fnOnFactorize &func) { m_onFactorize = func; }


		ComponentType GetComponentType(int compId) const;


		// Frequenza massima tra le sorgenti di tensione non-DC del circuito (0.0 se non ce ne sono).
		// Usata dalla UI per calibrare l'oscilloscopio (es. "Auto Sync": windowTime = 4 / f_max).
		double GetMaxFrequency() const;
	};
}