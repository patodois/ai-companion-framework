#pragma once
// O que o companion viu, em JPG pequeno. A imagem vem do jogo e vive so na memoria ate o pedido sair: nada vai para o disco.
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib, "windowscodecs")
#pragma comment(lib, "ole32")

namespace visao
{
	using Microsoft::WRL::ComPtr;

	struct Quadro
	{
		int l{ 0 }, a{ 0 };
		std::string bgr;  // tres bytes por ponto, sem sobra no fim da linha
	};

	inline std::string Jpg(Quadro& a_q, float a_qualidade)
	{
		struct Com
		{
			HRESULT h{ CoInitializeEx(nullptr, COINIT_MULTITHREADED) };
			~Com()
			{
				if (SUCCEEDED(h)) {
					CoUninitialize();
				}
			}
		} com;  // antes das pecas: sai depois delas
		if (a_q.l <= 0 || a_q.a <= 0 || a_q.bgr.size() != static_cast<std::size_t>(a_q.l) * a_q.a * 3) {
			return {};
		}
		ComPtr<IWICImagingFactory> f;
		ComPtr<IStream> s;
		ComPtr<IWICBitmapEncoder> e;
		ComPtr<IWICBitmapFrameEncode> q;
		ComPtr<IPropertyBag2> o;
		auto formato = GUID_WICPixelFormat24bppBGR;
		if (a_q.bgr.empty() || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &s)) ||
			FAILED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &e)) || FAILED(e->Initialize(s.Get(), WICBitmapEncoderNoCache)) || FAILED(e->CreateNewFrame(&q, &o))) {
			return {};
		}
		wchar_t nome[]{ L"ImageQuality" };
		PROPBAG2 op{};
		op.pstrName = nome;
		VARIANT v{};
		v.vt = VT_R4;
		v.fltVal = a_qualidade;
		o->Write(1, &op, &v);
		if (FAILED(q->Initialize(o.Get())) || FAILED(q->SetSize(a_q.l, a_q.a)) || FAILED(q->SetPixelFormat(&formato)) || formato != GUID_WICPixelFormat24bppBGR ||
			FAILED(q->WritePixels(a_q.a, a_q.l * 3, static_cast<UINT>(a_q.bgr.size()), reinterpret_cast<BYTE*>(a_q.bgr.data()))) || FAILED(q->Commit()) || FAILED(e->Commit())) {
			return {};
		}
		STATSTG st{};
		HGLOBAL h = nullptr;
		if (FAILED(s->Stat(&st, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(s.Get(), &h))) {
			return {};
		}
		std::string r;
		if (const auto* p = static_cast<const char*>(GlobalLock(h))) {
			r.assign(p, static_cast<std::size_t>(st.cbSize.QuadPart));
			GlobalUnlock(h);
		}
		return r;
	}

	inline std::string Base64(std::string_view a_t)
	{
		constexpr const char* L = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string r;
		r.reserve(a_t.size() * 4 / 3 + 4);
		for (std::size_t i = 0; i < a_t.size(); i += 3) {
			std::uint32_t n = 0;
			const auto k = std::min<std::size_t>(3, a_t.size() - i);
			for (std::size_t j = 0; j < 3; ++j) {
				n = (n << 8) | (j < k ? static_cast<std::uint8_t>(a_t[i + j]) : 0U);
			}
			for (std::size_t j = 0; j < 4; ++j) {
				r += j <= k ? L[(n >> (18 - 6 * j)) & 63] : '=';
			}
		}
		return r;
	}
}
