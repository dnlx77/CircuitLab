# Laboratorio virtuale: piano della prima tappa

## Obiettivo
Una seconda vista, "Laboratorio", accanto a quella a schema, per ragazzi delle medie e di un istituto tecnico.
Lo studente monta il circuito su un banco con componenti dall'aspetto reale e cavetti, lo accende,
lo misura con il multimetro e può passare allo schema elettrico dello stesso circuito.

Alla fine della tappa si deve poter fare: batteria, interruttore, resistenza e LED in serie;
acceso il circuito, il LED si illumina e il multimetro legge tensioni e correnti.

## Scelte di fondo
- Un solo circuito e due viste. La verità comune è quali terminali sono collegati tra loro; ogni vista
  conserva le proprie posizioni.
- Banco libero con cavetti, niente breadboard per ora.
- La vista laboratorio è una classe a parte (`src/ui/lab/`): `UI.cpp` gestisce solo il passaggio tra le viste.
- Il disegno del banco e dei componenti è separato dalla logica: la grafica si potrà rifare senza toccare il resto.

## Cosa manca oggi (verificato nel codice)
| Problema | Effetto sul banco | Rimedio |
|---|---|---|
| Un filo tra due terminali non si può togliere: il `Circuit` non sa scollegare | Non si può staccare un cavetto | Rimozione di un collegamento e ricostruzione dei nodi |
| Un terminale scollegato ferma la simulazione | Con un pezzo appoggiato sul banco non parte nulla | Modalità banco che accetta circuiti aperti e componenti liberi |
| Il riferimento delle tensioni è il simbolo di massa | Una batteria e un LED non hanno massa | Riferimento automatico in modalità banco |
| Il generatore è ideale | Un cortocircuito darebbe correnti assurde | Batteria con resistenza interna |

## Componenti nuovi
Compaiono anche nella vista a schema, con il loro simbolo.

| Componente | Modello | Sul banco |
|---|---|---|
| Batteria | Generatore continuo con resistenza interna (4,5 V, 9 V) | Pila con i morsetti + e − |
| LED | Diodo con tensione di soglia secondo il colore (rosso, giallo, verde, blu) | Si illumina in proporzione alla corrente |
| Lampadina | Resistenza con tensione e potenza nominali | Luminosità in proporzione alla potenza |
| Multimetro | Voltmetro (10 MΩ) o amperometro (resistenza piccola) | Display, selettore V / mA, due morsetti |

Resistenza e interruttore esistono già: servono solo il disegno sul banco (con il codice a colori per le resistenze).

## Passi
Ogni passo si chiude con test automatici o con una prova a schermo.

1. **Nucleo** (fatto). Scollegare due terminali; modalità banco (circuiti aperti, componenti liberi, assenza di massa). Test.
   Di riflesso, anche nello schema si potrà cancellare un filo.
2. **Componenti** (fatto). Batteria, LED, lampadina, multimetro: modello, simbolo, salvataggio, test.
3. **Banco** (fatto). Pulsante Schema / Laboratorio, cassetto, trascinamento dei pezzi, cavetti da attaccare e staccare.
4. **Vita sul banco** (fatto). Accensione, LED e lampadina luminosi, letture del multimetro, avvisi a parole
   (cortocircuito, troppa corrente nel LED).
5. **Le due viste insieme** (fatto). Collegamenti allineati nei due sensi, posizioni del banco salvate nel file,
   annulla e ripeti, disposizione automatica nei due sensi: schema ordinato dopo le modifiche sul banco,
   e banco con pochi incroci per i circuiti nati nello schema.
6. **Livelli ed esempi** (fatto). Scelta Medie / Istituto tecnico e tre o quattro montaggi pronti.

## I due livelli
| | Medie | Istituto tecnico |
|---|---|---|
| Cassetto | Batteria, generatore, resistenze a valori fissi, LED, lampadina, interruttore, diodo, induttore, condensatori, multimetro | Tutto quello del livello medie, con valori liberi |
| Informazioni | Parole semplici: "acceso", "troppa corrente" | Tensione, corrente, potenza, codice a colori |
| Impostazioni di simulazione | Nascoste | Nascoste |

Con la tappa 2 arrivano gli altri componenti (transistor, MOSFET, trasformatore...) e gli strumenti da
istituto tecnico; condensatore, condensatore elettrolitico, diodo, induttore e generatore sono già sul banco.
Fino ad allora un circuito che li usa resta nello schema: il passaggio al banco è bloccato con un avviso.

## Fuori da questa tappa
Alimentatore, oscilloscopio con sonde, potenziometro, pulsante, ohmmetro (tappa 2);
esperienze guidate e componenti che si bruciano (tappa 3).
