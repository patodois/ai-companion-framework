// SPDX-License-Identifier: MIT
//
// This file is under the MIT license, like examples/talk.py. The rest of the repository is under the GPL-3.0.
//
// MIT License
//
// Copyright (c) 2026 patodois
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once
// A ligacao entre um jogo e este programa. Dois canos locais: um de ida, um de volta. Explicada em docs/PROTOCOL.md.
#include <cstdint>
#include <string>
#include <Windows.h>

namespace canal
{
	// Muda quando um lado antigo deixaria de entender o outro. Um tipo de mensagem novo, que o outro lado pode ignorar, nao muda.
	constexpr std::uint32_t VERSAO = 1;

	enum Tipo : std::uint32_t
	{
		kOla = 21,       // ida, sempre a primeira: id = VERSAO; texto = quem chama; extra = linhas chave=valor do que nao muda ate o jogo fechar
		                 // volta: id = VERSAO do programa; extra = vazio, ou por que nao vai funcionar
		kLinha = 1,      // ida: texto = o que o jogador disse; extra = id do personagem \n carga \t partida \t item da memoria \t quando \n situacao
		kEsquece = 2,    // ida: outra partida, ou outro ponto dela, foi carregada
		kPrepara = 3,    // ida: texto = id do personagem com quem o jogador vai falar; liga a voz dele enquanto o jogador escreve
		kAjustes = 4,    // ida: texto = linhas chave=valor do que o jogador escolheu; vale ate a proxima
		kMicrofone = 5,  // ida: id = numero da escuta; texto = 1 uma fala, 2 fica aberto, - e + tapa e destapa os ouvidos do aberto, 0 ja falei, x fecha; extra = nomes que podem aparecer na fala, um por linha (no 2, a primeira linha diz quem chamar)
		kComentario = 6, // ida: texto = o que acabou de acontecer \x1F a frase que o jogo diria; extra = tamanho da gravacao \n a gravacao (WAV), e o mesmo de kLinha
		kVista = 7,      // ida: o que o personagem viu; texto = "largura altura", extra = BGR sem sobra (vazio = nao deu)
		kFala = 11,      // volta: texto = legenda; extra = arquivo WAV inteiro, 16 bits, um canal (vazio = so legenda)
		kPedaco = 22,    // volta, no lugar de kFala, so se o jogo mandou Voice.stream=1: extra = um pedaco da voz (WAV); texto = legenda, so no primeiro; extra vazio = a frase acabou
		kFim = 12,       // volta: acabou a resposta deste id
		kAcao = 14,      // volta: texto = o que o personagem decidiu fazer, por exemplo "do attack 3" ou "feel nice"
		kAviso = 13,     // volta: frase curta para o canto da tela
		kDitado = 16,    // volta: id = numero da escuta; texto = o que o jogador disse ao microfone; extra = por que nao deu, se nao deu
		kGesto = 17,     // volta: antes da fala a que pertence; texto = "look player", "emote scan high"; extra = em que ponto da fala, de 0 a 1
		kFalhou = 18,    // volta: o comentario deste id nao vai sair; o jogo diz o dele
		kOlha = 19,      // volta: ele quer ver; texto = "player", "ahead", "self" (ele mesmo, de frente), "up", "down", "left", "right" ou "behind"
		kNivel = 20,     // volta: id = numero da escuta; texto = volume da voz, de 0 a 100, dez vezes por segundo; "-" = parou de ouvir e esta escrevendo
		kMemoria = 15,   // volta: id = carga (muda a cada partida carregada); texto = id do personagem; extra = numero do ultimo item da memoria dele
	};

	struct Cabeca
	{
		std::uint32_t marca{ 0x43414946 };  // FIAC
		std::uint32_t tipo{ 0 };
		std::uint32_t id{ 0 };
		std::uint32_t nTexto{ 0 };
		std::uint32_t nExtra{ 0 };
	};

	struct Quadro
	{
		std::uint32_t tipo{ 0 };
		std::uint32_t id{ 0 };
		std::string texto;
		std::string extra;
	};

	constexpr std::uint32_t MAX_TEXTO = 64 * 1024;
	constexpr std::uint32_t MAX_EXTRA = 16 * 1024 * 1024;

	inline std::wstring Nome(std::uint32_t a_jogo, bool a_ida)
	{
		return L"\\\\.\\pipe\\AICompanionFramework-" + std::to_wstring(a_jogo) + (a_ida ? L"-in" : L"-out");
	}

	inline bool Tudo(HANDLE a_h, void* a_p, std::size_t a_n, bool a_escreve)
	{
		auto p = static_cast<char*>(a_p);
		while (a_n) {
			DWORD f = 0;
			const auto q = static_cast<DWORD>(a_n < 65536 ? a_n : 65536);
			if (!(a_escreve ? WriteFile(a_h, p, q, &f, nullptr) : ReadFile(a_h, p, q, &f, nullptr)) || !f) {
				return false;
			}
			p += f;
			a_n -= f;
		}
		return true;
	}

	inline bool Manda(HANDLE a_h, const Quadro& a_q)
	{
		if (a_q.texto.size() > MAX_TEXTO || a_q.extra.size() > MAX_EXTRA) {
			return false;
		}
		Cabeca c;
		c.tipo = a_q.tipo;
		c.id = a_q.id;
		c.nTexto = static_cast<std::uint32_t>(a_q.texto.size());
		c.nExtra = static_cast<std::uint32_t>(a_q.extra.size());
		std::string b(reinterpret_cast<const char*>(&c), sizeof(c));
		b += a_q.texto;
		b += a_q.extra;
		return Tudo(a_h, b.data(), b.size(), true);
	}

	inline bool Recebe(HANDLE a_h, Quadro& a_q)
	{
		Cabeca c;
		if (!Tudo(a_h, &c, sizeof(c), false) || c.marca != Cabeca{}.marca || c.nTexto > MAX_TEXTO || c.nExtra > MAX_EXTRA) {
			return false;
		}
		a_q.tipo = c.tipo;
		a_q.id = c.id;
		a_q.texto.resize(c.nTexto);
		a_q.extra.resize(c.nExtra);
		return Tudo(a_h, a_q.texto.data(), c.nTexto, false) && Tudo(a_h, a_q.extra.data(), c.nExtra, false);
	}
}
