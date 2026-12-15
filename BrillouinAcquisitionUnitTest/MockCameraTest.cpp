#include "stdafx.h"
#include "CppUnitTest.h"
#include <vector>
#include "../BrillouinAcquisition/src/Devices/Cameras/MockCamera.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace BrillouinAcquisitionUnitTest {

	namespace {
		// A connected MockCamera with a short exposure, so the simulated readout (a sleep) stays fast.
		struct ConnectedCamera {
			MockCamera camera;
			ConnectedCamera() {
				camera.connectDevice();
				camera.setSetting(CAMERA_SETTING::EXPOSURE, 0.001);
			}
		};

		// Counts how often a Qt signal was emitted and remembers its last bool argument.
		struct BoolSpy {
			int count{ 0 };
			bool last{ false };
			template <typename Sender, typename Signal>
			BoolSpy(Sender* sender, Signal signal) {
				QObject::connect(sender, signal, [this](bool value) { count++; last = value; });
			}
		};
	}

	// MockCamera is a fake camera (Debug builds only) that makes the Camera base class testable without hardware.
	// It simulates a 1000x1000 sensor with 8/12/16 bit encodings and binning up to 8x8.
	TEST_CLASS(MockCameraTest) {
	public:
		TEST_METHOD(ConnectAndDisconnectEmitSignalAndSetStatus) {
			MockCamera camera;
			BoolSpy spy(&camera, &MockCamera::connectedDevice);
			Assert::IsFalse(camera.getConnectionStatus());
			camera.connectDevice();
			Assert::IsTrue(camera.getConnectionStatus());
			Assert::IsTrue(spy.last);
			camera.disconnectDevice();
			Assert::IsFalse(camera.getConnectionStatus());
			Assert::IsFalse(spy.last);
			Assert::AreEqual(2, spy.count);
		}

		TEST_METHOD(ConnectReadsOptions) {
			MockCamera camera;
			camera.connectDevice();
			auto options = camera.getOptions();
			Assert::AreEqual((long long)1000, options.ROIWidthLimits[1]);
			Assert::AreEqual((size_t)3, options.pixelEncodings.size());
			Assert::AreEqual(2, camera.getNumberCameras());
		}

		TEST_METHOD(SixteenBitUsesUnsignedShort) {
			ConnectedCamera c;
			c.camera.setSetting(CAMERA_SETTING::ENCODING, L"16 bit");
			auto s = c.camera.getSettings();
			Assert::AreEqual(std::string("unsigned short"), s.readout.dataType);
			Assert::AreEqual(2 * s.roi.width_binned * s.roi.height_binned, (long long)s.roi.bytesPerFrame);
		}

		TEST_METHOD(EightBitUsesUnsignedChar) {
			ConnectedCamera c;
			c.camera.setSetting(CAMERA_SETTING::ENCODING, L"8 bit");
			auto s = c.camera.getSettings();
			Assert::AreEqual(std::string("unsigned char"), s.readout.dataType);
			Assert::AreEqual(s.roi.width_binned * s.roi.height_binned, (long long)s.roi.bytesPerFrame);
		}

		// The base class replaces an encoding the camera does not offer by the first offered one ("8 bit").
		TEST_METHOD(UnknownEncodingFallsBackToFirstOption) {
			ConnectedCamera c;
			c.camera.setSetting(CAMERA_SETTING::ENCODING, L"Mono32");
			Assert::AreEqual(std::wstring(L"8 bit"), c.camera.getSettings().readout.pixelEncoding);
		}

		TEST_METHOD(BinningDividesTheRoi) {
			ConnectedCamera c;
			auto s = c.camera.getSettings();
			s.roi.binning = L"2x2";
			s.roi.width_physical = 400;
			s.roi.height_physical = 200;
			c.camera.setSettings(s);
			auto r = c.camera.getSettings().roi;
			Assert::AreEqual((long long)2, r.binX);
			Assert::AreEqual((long long)200, r.width_binned);
			Assert::AreEqual((long long)100, r.height_binned);
		}

		// A physical size that is not a multiple of the binning is cut down to one.
		TEST_METHOD(RoiIsTrimmedToMultipleOfBinning) {
			ConnectedCamera c;
			auto s = c.camera.getSettings();
			s.roi.binning = L"4x4";
			s.roi.width_physical = 403;
			s.roi.height_physical = 202;
			c.camera.setSettings(s);
			auto r = c.camera.getSettings().roi;
			Assert::AreEqual((long long)400, r.width_physical);
			Assert::AreEqual((long long)200, r.height_physical);
		}

		TEST_METHOD(UnknownBinningFallsBackTo1x1) {
			ConnectedCamera c;
			auto s = c.camera.getSettings();
			s.roi.binning = L"3x3";
			c.camera.setSettings(s);
			Assert::AreEqual(std::wstring(L"1x1"), c.camera.getSettings().roi.binning);
			Assert::AreEqual((long long)1, c.camera.getSettings().roi.binX);
		}

		TEST_METHOD(ExposureAndGainAreStored) {
			ConnectedCamera c;
			c.camera.setSetting(CAMERA_SETTING::EXPOSURE, 0.002);
			c.camera.setSetting(CAMERA_SETTING::GAIN, 3.5);
			Assert::AreEqual(0.002, c.camera.getSettings().exposureTime);
			Assert::AreEqual(3.5, c.camera.getSettings().gain);
		}

		TEST_METHOD(SettingsChangeEmitsSignal) {
			ConnectedCamera c;
			int count = 0;
			QObject::connect(&c.camera, &MockCamera::settingsChanged, [&count](CAMERA_SETTINGS) { count++; });
			c.camera.setSetting(CAMERA_SETTING::GAIN, 1);
			Assert::AreEqual(1, count);
		}

		TEST_METHOD(CameraNumberRoundTrip) {
			MockCamera camera;
			camera.setCameraNumber(1);
			Assert::AreEqual(1, camera.getCameraNumber());
		}

		TEST_METHOD(AcquiredImageIsFilledWithinPixelRange) {
			ConnectedCamera c;
			auto s = c.camera.getSettings();
			s.roi.width_physical = 50;
			s.roi.height_physical = 40;
			c.camera.startAcquisition(s);
			auto bytes = c.camera.getSettings().roi.bytesPerFrame;
			Assert::AreEqual(50 * 40, bytes);
			std::vector<std::byte> buffer(bytes, std::byte{ 0 });
			c.camera.getImageForAcquisition(buffer.data(), false);
			// The simulated image starts at 10 % of the range (8 bit: 25) and never wraps around.
			for (auto b : buffer) {
				Assert::IsTrue((unsigned char)b >= 25);
			}
			c.camera.stopAcquisition();
		}

		TEST_METHOD(SixteenBitImageHasTwoBytesPerPixel) {
			ConnectedCamera c;
			c.camera.setSetting(CAMERA_SETTING::ENCODING, L"16 bit");
			auto s = c.camera.getSettings();
			s.roi.width_physical = 10;
			s.roi.height_physical = 10;
			c.camera.startAcquisition(s);
			std::vector<unsigned short> pixels(100, 0);
			c.camera.getImageForAcquisition((std::byte*)pixels.data(), false);
			c.camera.stopAcquisition();
			for (auto p : pixels) {
				Assert::IsTrue(p >= 6553);	// 10 % of 65536
			}
		}

		TEST_METHOD(AcquisitionEmitsRunningSignals) {
			ConnectedCamera c;
			BoolSpy spy(&c.camera, &MockCamera::s_acquisitionRunning);
			c.camera.startAcquisition(c.camera.getSettings());
			Assert::IsTrue(c.camera.m_isAcquisitionRunning);
			Assert::IsTrue(spy.last);
			c.camera.stopAcquisition();
			Assert::IsFalse(c.camera.m_isAcquisitionRunning);
			Assert::IsFalse(spy.last);
		}

		TEST_METHOD(AcquisitionWithPreviewFlagEmitsImageReady) {
			ConnectedCamera c;
			c.camera.startAcquisition(c.camera.getSettings());
			int images = 0;
			QObject::connect(&c.camera, &MockCamera::s_imageReady, [&images]() { images++; });
			std::vector<std::byte> buffer(c.camera.getSettings().roi.bytesPerFrame);
			c.camera.getImageForAcquisition(buffer.data(), true);
			Assert::AreEqual(1, images);
			c.camera.stopAcquisition();
		}

		TEST_METHOD(PreviewStartStopEmitsSignals) {
			ConnectedCamera c;
			BoolSpy spy(&c.camera, &MockCamera::s_previewRunning);
			c.camera.startPreview();
			Assert::IsTrue(c.camera.m_isPreviewRunning);
			Assert::IsTrue(spy.last);
			c.camera.stopPreview();
			Assert::IsFalse(c.camera.m_isPreviewRunning);
			Assert::IsFalse(spy.last);
		}

		TEST_METHOD(PreviewDoesNotStartDuringAcquisition) {
			ConnectedCamera c;
			c.camera.startAcquisition(c.camera.getSettings());
			c.camera.startPreview();
			Assert::IsFalse(c.camera.m_isPreviewRunning);
			c.camera.stopAcquisition();
		}

		TEST_METHOD(PreviewResumesAfterAcquisition) {
			ConnectedCamera c;
			c.camera.startPreview();
			c.camera.startAcquisition(c.camera.getSettings());
			Assert::IsFalse(c.camera.m_isPreviewRunning);
			c.camera.stopAcquisition();
			Assert::IsTrue(c.camera.m_isPreviewRunning);
			c.camera.stopPreview();
		}
	};
}
