#include "stdafx.h"
#include "CppUnitTest.h"
#include "../BrillouinAcquisition/src/lib/math/simplemath.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace BrillouinAcquisitionUnitTest {

	// The scan grid is built from simplemath::linspace (positions along one axis) and the automatic
	// scan order from simplemath::tag_sort_inverse (axis with the most steps is scanned first).
	TEST_CLASS(ScanGridHelpersTest) {
	public:
		TEST_METHOD(LinspaceThreePoints) {
			auto xs = simplemath::linspace(0.0, 10.0, 3);
			Assert::AreEqual((size_t)3, xs.size());
			Assert::AreEqual(0.0, xs[0], 1e-12);
			Assert::AreEqual(5.0, xs[1], 1e-12);
			Assert::AreEqual(10.0, xs[2], 1e-12);
		}

		TEST_METHOD(LinspaceNegativeRange) {
			auto xs = simplemath::linspace(-4.0, 4.0, 5);
			Assert::AreEqual((size_t)5, xs.size());
			Assert::AreEqual(-4.0, xs.front(), 1e-12);
			Assert::AreEqual(0.0, xs[2], 1e-12);
			Assert::AreEqual(4.0, xs.back(), 1e-12);
		}

		// A single step must give just the start value (the spacing would be a division by zero).
		TEST_METHOD(LinspaceSinglePointIsMin) {
			auto xs = simplemath::linspace(2.5, 9.0, 1);
			Assert::AreEqual((size_t)1, xs.size());
			Assert::AreEqual(2.5, xs[0], 1e-12);
		}

		TEST_METHOD(TagSortInverseOrdersLargestFirst) {
			auto order = simplemath::tag_sort_inverse(std::vector<int>{ 3, 10, 5 });
			Assert::AreEqual((size_t)3, order.size());
			Assert::AreEqual((size_t)1, order[0]);
			Assert::AreEqual((size_t)2, order[1]);
			Assert::AreEqual((size_t)0, order[2]);
		}
	};
}
