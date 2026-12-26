#pragma once
#include <string>
#include <SFML/Graphics.hpp>

#include "UI/lab/BenchTypes.h"

namespace CircuitLab::Lab {

	// Il disegno del banco: qui e solo qui si decide l'aspetto dei pezzi e dei cavetti

	// Un pezzo con i suoi morsetti, centrato sull'origine di states.transform
	void DrawPart(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states);

	// La scritta sotto a un pezzo (sigla e valore), da disegnare dopo i cavetti perché non la coprano
	void DrawPartLabel(sf::RenderTarget &target, const sf::Font &font, const PartState &part, const sf::RenderStates &states);

	// Testo (UTF-8) centrato sul punto dato
	void DrawLabel(sf::RenderTarget &target, const sf::Font &font, const std::string &text, sf::Vector2f center,
		unsigned int size, sf::Color color, const sf::RenderStates &states = sf::RenderStates::Default);

	void DrawRoundedBox(sf::RenderTarget &target, sf::Vector2f center, sf::Vector2f size, float radius,
		sf::Color fill, const sf::RenderStates &states = sf::RenderStates::Default,
		sf::Color outline = sf::Color::Transparent, float outlineThickness = 0.0f);

	// Una spezzata spessa (i fili del banco)
	void DrawThickLine(sf::RenderTarget &target, const std::vector<Vec2> &points, float width, sf::Color color,
		const sf::RenderStates &states = sf::RenderStates::Default);

	// Il colore di un cavetto: rosso verso un positivo, nero verso un negativo, altrimenti uno
	// della serie, sempre lo stesso per la stessa coppia di morsetti
	sf::Color CableColor(const Cable &cable, ComponentType typeA, ComponentType typeB);

	// Nome di un tipo di pezzo, come lo legge lo studente
	std::string PartName(ComponentType type);
}
