#include "stdafx.h"
#include "CppUnitTest.h"
#include "../BrillouinAcquisition/src/Acquisition/AcquisitionModes/Brillouin.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace BrillouinAcquisitionUnitTest {

	// BRILLOUIN_SETTINGS keeps the scan region (xMin ... zSteps) private and only exposes read-only
	// references; the setX() functions enforce the limits and keep min <= max.
	TEST_CLASS(BrillouinSettingsTest) {
	public:
		TEST_METHOD(Defaults) {
			auto s = BRILLOUIN_SETTINGS{};
			Assert::AreEqual(0.0, s.xMin);
			Assert::AreEqual(10.0, s.xMax);
			Assert::AreEqual(3, s.xSteps);
			Assert::AreEqual(1, s.zSteps);
		}

		TEST_METHOD(MinAboveMaxPushesMaxUp) {
			auto s = BRILLOUIN_SETTINGS{};
			s.setXMin(20);
			Assert::AreEqual(20.0, s.xMin);
			Assert::AreEqual(20.0, s.xMax);
		}

		TEST_METHOD(MaxBelowMinPushesMinDown) {
			auto s = BRILLOUIN_SETTINGS{};
			s.setYMax(-5);
			Assert::AreEqual(-5.0, s.yMax);
			Assert::AreEqual(-5.0, s.yMin);
		}

		TEST_METHOD(ValuesInsideRangeAreKept) {
			auto s = BRILLOUIN_SETTINGS{};
			s.setZMax(8);
			s.setZMin(2);
			Assert::AreEqual(2.0, s.zMin);
			Assert::AreEqual(8.0, s.zMax);
		}

		TEST_METHOD(PositionsAreClampedToLimits) {
			auto s = BRILLOUIN_SETTINGS{};
			s.setXMax(5e6);
			Assert::AreEqual(1e6, s.xMax);
			s.setXMin(-5e6);
			Assert::AreEqual(-1e6, s.xMin);
		}

		TEST_METHOD(StepsAreClampedToLimits) {
			auto s = BRILLOUIN_SETTINGS{};
			s.setXSteps(0);
			Assert::AreEqual(1, s.xSteps);
			s.setYSteps(-4);
			Assert::AreEqual(1, s.ySteps);
			s.setZSteps(200000);
			Assert::AreEqual(100000, s.zSteps);
		}

		TEST_METHOD(AssignmentCopiesRegionAndCalibrationSettings) {
			auto a = BRILLOUIN_SETTINGS{};
			a.setXMin(-3);
			a.setXMax(7);
			a.setXSteps(11);
			a.setZSteps(4);
			a.sample = "EOM";
			a.nrCalibrationImages = 25;
			a.calibrationExposureTime = 0.5;

			auto b = BRILLOUIN_SETTINGS{};
			b = a;

			Assert::AreEqual(-3.0, b.xMin);
			Assert::AreEqual(7.0, b.xMax);
			Assert::AreEqual(11, b.xSteps);
			Assert::AreEqual(4, b.zSteps);
			Assert::AreEqual(std::string{ "EOM" }, b.sample);
			Assert::AreEqual(25, b.nrCalibrationImages);
			Assert::AreEqual(0.5, b.calibrationExposureTime);
		}
	};
}
