#pragma once
// What the companion saw, as a small JPG. The image comes from the game and lives only in memory until the request goes out: nothing goes to the disk.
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

namespace vision
{
	using Microsoft::WRL::ComPtr;

	struct Packet
	{
		int l{ 0 }, a{ 0 };
		std::string bgr;  // three bytes per pixel, with no padding at the end of the line
	};

	inline std::string Jpg(Packet& a_q, float a_quality)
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
		} comStarted;  // before the pieces: released after them
		if (a_q.l <= 0 || a_q.a <= 0 || a_q.bgr.size() != static_cast<std::size_t>(a_q.l) * a_q.a * 3) {
			return {};
		}
		ComPtr<IWICImagingFactory> f;
		ComPtr<IStream> s;
		ComPtr<IWICBitmapEncoder> e;
		ComPtr<IWICBitmapFrameEncode> q;
		ComPtr<IPropertyBag2> o;
		auto formatOf = GUID_WICPixelFormat24bppBGR;
		if (a_q.bgr.empty() || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &s)) ||
			FAILED(f->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &e)) || FAILED(e->Initialize(s.Get(), WICBitmapEncoderNoCache)) || FAILED(e->CreateNewFrame(&q, &o))) {
			return {};
		}
		wchar_t name[]{ L"ImageQuality" };
		PROPBAG2 op{};
		op.pstrName = name;
		VARIANT v{};
		v.vt = VT_R4;
		v.fltVal = a_quality;
		o->Write(1, &op, &v);
		if (FAILED(q->Initialize(o.Get())) || FAILED(q->SetSize(a_q.l, a_q.a)) || FAILED(q->SetPixelFormat(&formatOf)) || formatOf != GUID_WICPixelFormat24bppBGR ||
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
