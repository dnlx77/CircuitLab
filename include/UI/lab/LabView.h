#pragma once
#include <functional>
#include <optional>
#include <string>
#include <SFML/Graphics.hpp>

#include "UI/lab/BenchInfo.h"
#include "UI/lab/BenchLife.h"
#include "UI/lab/BenchTypes.h"

namespace CircuitLab::Lab {

	// La vista "Laboratorio": il banco con i pezzi e i cavetti, il cassetto dei componenti e i
	// gesti dello studente. Non tiene un proprio circuito: lo legge e lo modifica attraverso
	// Host, così schema e banco sono due viste della stessa cosa.
	class LabView {
	public:
		struct Host {
			std::function<Snapshot()> snapshot;
			std::function<void()> beginEdit;                    // prima di ogni modifica (annulla)
			std::function<void(ComponentType, Vec2)> addPart;   // nella posizione data del banco
			std::function<void(int)> removePart;
			std::function<void(int, Vec2)> movePart;
			std::function<void(TerminalRef, TerminalRef)> connect;
			std::function<void(TerminalRef, TerminalRef)> disconnect;
			std::function<void(int)> toggleSwitch;
			std::function<void(int, ComponentValue, double)> setValue;
			std::function<void(int, WaveFormType)> setWaveForm; // generatore: la forma del segnale
			std::function<void(int)> drawValueFields;           // campi ImGui delle proprietà di un pezzo
			std::function<Power()> power;                       // banco acceso e correnti dei pezzi
		};

		static constexpr float DRAWER_WIDTH = 196.0f; // il cassetto, a sinistra, in pixel

		LabView(const sf::Font &font, Host host);

		Level GetLevel() const { return m_level; }
		void SetLevel(Level level) { m_level = level; }

		// Dimentica selezione e gesto in corso (circuito cambiato, o si lascia il banco)
		void Reset();
		void ResetZoom();
		// Inquadra il rettangolo dato (coordinate del banco) in un'area di canvas pixel, lasciando
		// libera in alto una fascia di top pixel. Se ci sta già a grandezza naturale non cambia scala
		void Fit(Vec2 low, Vec2 high, Vec2 canvas, float top);
		float GetZoom() const { return m_zoom; }

		// L'area della finestra (pixel) assegnata al banco
		void SetCanvas(const sf::FloatRect &pixels, const sf::Vector2u &windowSize);

		void HandleEvent(const sf::Event &event, const sf::RenderWindow &window);
		void Draw(sf::RenderWindow &window);
		void DrawGui(); // finestra ImGui del pezzo selezionato

		// Il suggerimento (o l'avviso) da mostrare nella barra di stato
		std::string StatusText() const;
		bool HasWarning() const;

	private:
		enum class Gesture { none, newPart, part, cable, plug, pan };

		struct Action {
			Gesture gesture = Gesture::none;
			ComponentType type = ComponentType::resistor; // newPart
			int partId = -1;                              // part
			Vec2 grab;                                    // part: dal centro al punto preso
			sf::Vector2i startPixel;
			TerminalRef from{ -1, -1 };                   // cable e plug: il capo fermo
			Cable cable;                                  // plug: il cavetto che si sta staccando
			bool moved = false;
			bool sticky = false;                          // cavetto avviato con un click: si chiude col successivo
			bool onSelector = false;                      // premuto sul selettore del multimetro
		};

		// Cosa c'è sotto il mouse
		struct Hit {
			std::optional<TerminalRef> post;
			std::optional<std::pair<Cable, int>> plug;    // cavetto e capo (0 = a, 1 = b)
			std::optional<int> part;
			std::optional<Cable> cable;
		};

		const sf::Font &m_font;
		Host m_host;
		Level m_level = Level::middleSchool;

		sf::FloatRect m_canvas;
		sf::Vector2u m_windowSize;
		Vec2 m_origin;          // punto del banco nell'angolo in alto a sinistra dell'area
		float m_zoom = 1.0f;

		Action m_action;
		sf::Vector2i m_mousePixel;
		std::optional<int> m_selectedPart;
		std::optional<Cable> m_selectedCable;

		std::string m_warning;
		sf::Clock m_warningClock;

		sf::View View() const;
		Vec2 WorldAt(const sf::RenderWindow &window, sf::Vector2i pixel) const;
		bool InCanvas(sf::Vector2i pixel) const;
		bool InDrawer(sf::Vector2i pixel) const;
		float DrawerItemHeight() const;
		std::optional<ComponentType> DrawerItemAt(sf::Vector2i pixel) const;

		Hit HitTest(const Snapshot &snapshot, Vec2 p) const;
		void Press(const sf::Event::MouseButtonPressed &event, const sf::RenderWindow &window);
		void Move(sf::Vector2i pixel, const sf::RenderWindow &window);
		void Release(sf::Vector2i pixel, const sf::RenderWindow &window);
		void TryConnect(const Snapshot &snapshot, TerminalRef a, TerminalRef b);
		void DeleteSelected();
		void Warn(std::string text);

		void DrawBench(sf::RenderWindow &window) const;
		void DrawCables(sf::RenderWindow &window, const Snapshot &snapshot, Vec2 mouse) const;
		void DrawDrawer(sf::RenderWindow &window) const;
		void DrawBadge(sf::RenderWindow &window, const PartState &part, const PartLife &life) const;
		void DrawChoices(const PartState &part);
		void DrawGeneratorChoices(const PartState &part);
		void DrawValueCombo(const PartState &part, const char *title, const std::vector<Choice> &choices);
		void DrawWarnings(sf::RenderWindow &window, const std::vector<std::string> &warnings) const;
	};
}
