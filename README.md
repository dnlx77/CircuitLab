# CircuitLab

CircuitLab è un simulatore di circuiti elettrici analogici scritto in C++20 con interfaccia grafica.
Permette di costruire circuiti interattivamente su un canvas, collegare i componenti ed eseguire
una simulazione basata sulla Modified Nodal Analysis (MNA) per calcolare tensioni ai nodi e
correnti nei rami.

## Funzionalità

- Canvas interattivo per posizionare e collegare componenti
- Simulazione nel tempo basata sulla Modified Nodal Analysis (MNA), con modelli companion per i
  componenti dinamici e Newton-Raphson per quelli non lineari
- Componenti supportati: resistore, generatore di tensione (continua, sinusoidale, onda quadra),
  condensatore (anche elettrolitico, polarizzato), induttore, interruttore, deviatore, diodo, transistor bipolare NPN e PNP,
  MOSFET ad arricchimento a canale N e P, trasformatore, massa
- Componenti da laboratorio: batteria (con resistenza interna), LED di quattro colori, lampadina
  (definita da tensione e potenza nominali) e multimetro, voltmetro o amperometro, con la lettura
  accanto al simbolo
- Vista **Laboratorio**, accanto allo schema: un banco dove si montano i pezzi presi dal cassetto
  e si collegano con i cavetti; il circuito è lo stesso nelle due viste
- Oscilloscopio (ImPlot) con sonde di tensione e di corrente, pallini della corrente sui fili
  e finestra dei risultati in tempo reale
- Salvataggio e caricamento dei circuiti in JSON, annulla e ripeti
- Libreria di 35 circuiti di esempio, dal partitore di tensione all'oscillatore a sfasamento, e 4 montaggi
  pronti per il laboratorio
- Separazione netta tra logica di simulazione (`CircuitLabCore`) e layer UI

## Struttura del progetto
CircuitLab/
├── include/
│   ├── App/            # Mediator dell'applicazione
│   ├── Common/         # Tipi condivisi (ComponentType, SimulationOutput, Logger)
│   ├── Components/     # Modelli dei componenti (Resistor, Capacitor, Diode, Transistor, Mosfet...)
│   ├── Core/           # Motore MNA (Circuit, Solver, NonlinearSolve, TransientStepper)
│   ├── IO/             # Salvataggio e caricamento JSON (IOManager)
│   └── UI/             # Layer UI (UI, ComponentView, WireGraph; lab/ = banco del laboratorio)
├── src/
│   ├── app/            # Application.cpp
│   ├── components/     # Implementazioni dei componenti
│   ├── core/           # Circuit.cpp, Solver.cpp, NonlinearSolve.cpp, TransientStepper.cpp
│   ├── io/             # IOManager.cpp
│   └── ui/             # UI.cpp, ComponentView.cpp, WireGraph.cpp, FileDialog.cpp; UILab.cpp e lab/
├── CircuitLabCore/     # Libreria statica del nucleo di simulazione (core/, components/, Logger)
├── tests/              # Test automatici (Catch2) del nucleo di simulazione
├── external/           # Librerie di terze parti (submodules)
│   ├── SFML/
│   ├── imgui/
│   ├── imgui-sfml/
│   ├── implot/
│   ├── eigen/
│   ├── nlohmann-json/
│   └── catch2/
├── lib/                # Librerie SFML precompilate
├── assets/             # Font dell'interfaccia e circuiti di esempio (assets/examples)
├── CircuitLab/         # File di progetto Visual Studio dell'applicazione
└── CircuitLab.slnx     # File di soluzione Visual Studio

## Dipendenze

| Libreria | Versione | Utilizzo |
|---|---|---|
| [SFML](https://www.sfml-dev.org/) | 3.0.2 | Finestra, rendering, eventi |
| [ImGui](https://github.com/ocornut/imgui) | 1.91.9 | Pannelli GUI |
| [imgui-sfml](https://github.com/SFML/imgui-sfml) | latest | Backend ImGui per SFML (compilato dai sorgenti) |
| [ImPlot](https://github.com/epezent/implot) | latest | Grafici dell'oscilloscopio |
| [Eigen](https://eigen.tuxfamily.org/) | 3.x (header-only) | Algebra lineare (solver MNA) |
| [nlohmann-json](https://github.com/nlohmann/json) | 3.x | Salvataggio/caricamento JSON |
| [Catch2](https://github.com/catchorg/Catch2) | 3.16.1 (single header, in `external/catch2`) | Test automatici |

## Per iniziare

### Prerequisiti

- Windows 10/11
- Visual Studio con supporto C++20 e ai file di soluzione `.slnx`
- Git (per clonare i submodule)

### Clonare il repository

```bash
git clone https://github.com/dnlx77/CircuitLab.git
cd CircuitLab
git submodule update --init --recursive
```

### Compilazione

1. Aprire `CircuitLab.slnx` con Visual Studio
2. Selezionare la configurazione `Debug | x64` oppure `Release | x64`
3. Compilare la soluzione (`Ctrl+Shift+B`)

> **Nota:** Le librerie precompilate di SFML devono essere collocate in `lib/SFML/`
> (le DLL in `lib/SFML/bin/`), rispettando la struttura delle sottocartelle `Debug/` e
> `Release/` attesa dal progetto. imgui-sfml e ImPlot si compilano dai sorgenti in `external/`.

### Test

I test (Catch2) coprono il nucleo di simulazione, senza interfaccia grafica: modello del
transistor NPN/PNP in tutte le regioni (confrontato con una soluzione indipendente delle
equazioni di Ebers-Moll), MOSFET a canale N e P in interdizione, saturazione e triodo e
con drain e source scambiati, convergenza di Newton su circuiti difficili (trigger di Schmitt,
amplificatore, multivibratore astabile), punto di lavoro DC, circuiti lineari, i collegamenti
che si tolgono e la modalità banco (circuiti incompleti e senza massa), batteria, LED,
lampadina e multimetro, e la geometria, la disposizione automatica, le luci, le letture, gli avvisi e i due livelli del banco del laboratorio. Provano anche la topologia dei fili (`WireGraph`) e il salvataggio JSON dei componenti.

```bash
msbuild CircuitLab.slnx /p:Configuration=Release /p:Platform=x64
bin\tests\Release\CircuitLabTests.exe
```

Il nucleo (circuito, solver, componenti) è la libreria statica `CircuitLabCore`, referenziata
sia dall'applicazione sia dai test: i sorgenti sono elencati e compilati una volta sola. Si può
compilare anche solo `tests/CircuitLabTests.vcxproj`, che non collega SFML (usa solo i suoi header, per `sf::Vector2f`). Conviene lanciare i
test in `Release`: in `Debug` Eigen non è ottimizzato e la suite impiega alcuni minuti invece di
qualche secondo. Opzioni utili: `CircuitLabTests.exe "[transistor]"` esegue solo i test con quell'etichetta
(`[solver]`, `[dc]`, `[circuit]`...), `--list-tests` li elenca. Ogni bug corretto dovrebbe
lasciare un test che lo riproduce.

Per misurare le prestazioni del passo di simulazione c'è anche un benchmark, nascosto dalla suite
normale: `CircuitLabTests.exe "[bench]"` stampa i microsecondi per passo su alcuni circuiti
(RC lineari, amplificatore, trigger di Schmitt, multivibratore, scala di diodi). Da lanciare in
`Release` prima e dopo una modifica al solver o ai componenti.

### Utilizzo

L'interfaccia ha una barra dei menu in alto, una barra degli strumenti con i comandi di
simulazione e una barra di stato in fondo; il canvas occupa tutto il resto.

| Menu | Voci |
|---|---|
| **File** | Nuovo (`Ctrl+N`), Apri (`Ctrl+O`), Salva (`Ctrl+S`), Salva con nome (`Ctrl+Maiusc+S`), Esci |
| **Modifica** | Annulla (`Ctrl+Z`), Ripeti (`Ctrl+Y`), Elimina selezione (`Canc`), Ruota di 45 gradi (`Q`), Specchia (`F`) |
| **Componenti** | Tutti i componenti per categoria: si sceglie una voce, il simbolo segue il mouse e ogni click lo posa; `Esc` o click destro per finire |
| **Simulazione** | Avvia (`F5`), Pausa (`F6`), Stop (`F7`), passo di tempo, velocita', partenza dal punto di lavoro DC |
| **Esempi** | Circuiti pronti, divisi per categoria: aprirne uno imposta anche passo di tempo, velocita' e oscilloscopio, e lo avvia |
| **Visualizza** | Oscilloscopio, finestra Risultati, pallini della corrente e loro velocita', griglia, aggancio e passo della griglia, reset dello zoom |

La barra degli strumenti ripete Avvia/Pausa/Stop e i selettori di passo di tempo e velocita'.

Sul canvas:

| Input | Azione |
|---|---|
| `R`, `C`, `A`, `L`, `V`, `G`, `S`, `Y`, `D`, `J`, `K`, `M`, `P`, `T` + click sinistro | Posa subito il componente (resistore, condensatore, condensatore elettrolitico, induttore, generatore, massa, interruttore, deviatore, diodo, transistor NPN/PNP, MOSFET a canale N/P, trasformatore) |
| `B`, `E`, `H`, `U` + click sinistro | Posa subito batteria, LED, lampadina, multimetro |
| `N` + click sinistro | Posa un nodo libero |
| Click sinistro su un terminale | Seleziona il terminale |
| Click sinistro su un secondo terminale | Collega i due terminali |
| Click sinistro su un filo, poi `Canc` | Cancella il filo e scollega i terminali che univa |
| Trascinamento col tasto destro | Sposta componenti e nodi |
| Rotella / tasto centrale | Zoom / spostamento della vista |

### Laboratorio

I pulsanti **Schema** e **Laboratorio** nella barra degli strumenti cambiano vista. Sul banco:

| Gesto | Effetto |
|---|---|
| Trascinare un pezzo dal cassetto (o cliccarlo) | Lo mette sul banco |
| Trascinare da un morsetto a un altro (o cliccarli uno dopo l'altro) | Stende un cavetto |
| Trascinare lo spinotto di un cavetto | Lo sposta su un altro morsetto, o lo stacca se lasciato sul banco |
| Click su un cavetto, poi la **X** o `Canc` | Toglie il cavetto |
| Trascinare un pezzo | Lo sposta; lasciato sul cassetto, lo toglie |
| Click su un interruttore o sul selettore del multimetro | Lo aziona |
| Click su un pezzo | Mostra le sue proprietà |
| Rotella / tasto centrale | Zoom / spostamento della vista |

Con **Accendi** il banco prende vita: LED e lampadine si illuminano in base alla corrente e alla
potenza, il multimetro mostra la lettura (in V o in mA secondo il selettore) e un avviso a parole
segnala cortocircuiti, troppa corrente in un LED, in un diodo o nel multimetro, lampadine sovralimentate ed elettrolitici montati al contrario. In mA il multimetro va in serie: se sta in parallelo a un pezzo lo schermo dice ERRORE e l'avviso spiega come collegarlo.

Nel cassetto ci sono batteria, generatore, interruttore, resistenza, lampadina, LED, diodo, induttore,
condensatore ceramico (con il codice stampato: `104` = 100 nF), condensatore elettrolitico (con la
striscia del polo negativo) e multimetro. Un condensatore tiene la carica anche staccato, come quello vero. Sul banco il tempo
scorre sempre in scala reale: passo e velocità scelti nello schema tornano quando si esce.

Il **generatore** dà una tensione continua, sinusoidale o a onda quadra; sul suo schermo si leggono
tensione e frequenza. Fino a 2 Hz si vede il LED lampeggiare e il multimetro seguire il segnale. Da
5 Hz a 100 Hz il banco fa quello che fanno l'occhio e il tester: la luce segue la corrente media e il
multimetro mostra il valore efficace, segnato con `~`. Oltre i 100 Hz il banco non calcola e rimanda
allo schema, dove c'è l'oscilloscopio.

Sulla barra del banco si sceglie il **Livello**:

| | Medie | Istituto tecnico |
|---|---|---|
| Valori dei pezzi | Si scelgono tra pezzi pronti (resistenze, pile, lampadine, condensatori, induttori, segnali del generatore) | Si scrivono liberamente |
| Finestra del pezzo | Parole semplici ("acceso", "la corrente si ferma") | Tensione, corrente, potenza, colori della resistenza |
| Sul banco | La parola "acceso", "poca luce" o "troppa corrente" sopra a LED e lampadine; "si carica", "carico" o "si scarica" sopra ai condensatori | Solo il disegno |

**Montaggi pronti** apre sul banco un circuito da provare, con la sua spiegazione: la prima lampadina,
un LED con la sua resistenza, due lampadine in serie, due lampadine in parallelo. Si trovano anche nel
menu Esempi.

Il banco non richiede il simbolo di massa: in un circuito senza massa lo 0 V è il polo negativo
della batteria o del generatore, anche quando lo si guarda nello schema.

Dopo ogni modifica fatta sul banco lo schema viene ridisegnato in modo ordinato (generatore a sinistra,
serie in riga, rami in parallelo uno sotto l'altro), indipendentemente da dove stanno i pezzi.

Al contrario, un circuito nato nello schema viene disposto sul banco da solo, in modo che i cavetti si
incrocino il meno possibile e non passino sopra ai pezzi. Per ora il banco ha solo i pezzi del cassetto:
se il circuito usa altri componenti (transistor, MOSFET, trasformatore, massa...) non si passa al
laboratorio, e un avviso dice quali mancano. Sul banco la massa non serve: nello schema il suo simbolo indica
dove sta lo 0 V, al polo negativo della pila o del generatore; non è un componente, e sparisce se si mette una massa vera.

### Circuiti di esempio

| Categoria | Circuiti |
|---|---|
| Circuiti di base | Partitore di tensione, Ponte di Wheatstone, Luce delle scale con due deviatori |
| Condensatori e induttori | Carica e scarica di un condensatore, Filtro passa-basso RC, Filtro passa-alto RC, Risonanza RLC serie, Oscillazione smorzata RLC |
| Diodi | Curva caratteristica del diodo, Raddrizzatore a semionda, Ponte di Graetz con filtro, Limitatore a diodi, Duplicatore di tensione |
| Trasformatori e alimentatori | Trasformatore riduttore, Alimentatore da rete, Convertitore boost (elevatore), Convertitore buck (abbassatore) |
| Transistor | Transistor come interruttore, Inseguitore di emettitore, Amplificatore a emettitore comune, Amplificatore differenziale, Specchio di corrente, Stadio finale push-pull |
| MOSFET | MOSFET come interruttore (carico induttivo), Amplificatore a source comune, Inverter CMOS |
| Oscillatori e multivibratori | Multivibratore astabile (lampeggiatore), Flip-flop (memoria a due stati), Trigger di Schmitt, Oscillatore a sfasamento |
| Porte logiche | Porta OR a diodi, Porta AND a diodi, Porta NAND a diodi e transistor (DTL), Porta NAND CMOS, Porta NOR CMOS |
| Montaggi da laboratorio | La prima lampadina, Un LED e la sua resistenza, Due lampadine in serie, Due lampadine in parallelo |

Ogni esempio è un normale file di CircuitLab in `assets/examples` (la compilazione li copia in
`examples` accanto all'eseguibile): si può aprire, modificare e salvare come qualunque altro. Il file
`examples.json` li elenca con titolo, spiegazione, impostazioni di simulazione e sonde
dell'oscilloscopio. Per aggiungerne uno basta salvarlo in quella cartella e aggiungere la sua voce
all'elenco; i componenti delle sonde si indicano con il numero che hanno sul canvas (la 3 di "R3").
I montaggi per il laboratorio hanno in più `"bench": true`, nessuna sonda e la posizione di ogni pezzo
sul banco.

I test con l'etichetta `[examples]` simulano ogni esempio con le sue impostazioni e ne confrontano il
comportamento con la teoria (guadagni, frequenze, soglie, tabelle della verita'), oltre a verificare
che i fili disegnati corrispondano ai collegamenti elettrici.

## Architettura

CircuitLab segue il pattern **Mediator**:

- `Application` possiede sia `Circuit` che `UI` e li collega tramite callback
- `Circuit` gestisce i componenti e costruisce il sistema MNA con lazy evaluation
- `Solver` risolve il sistema lineare `A·x = b` (equilibratura di Ruiz, LU con pivot parziale e ripiego sulla QR a pivot di colonna)
- `UI` gestisce rendering e interazione utente, comunicando con `Application`
  tramite callback `std::function`
- `ComponentView` mantiene i dati visivi (posizione, rotazione) separati dai dati
  di simulazione (`Component`)

## Roadmap

- [ ] File di configurazione per dimensioni finestra e preferenze UI

## Licenza

Questo progetto è distribuito sotto licenza MIT. Consulta il file [LICENSE](LICENSE) per i dettagli.