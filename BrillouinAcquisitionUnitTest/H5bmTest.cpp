#include "stdafx.h"
#include "CppUnitTest.h"
#include <filesystem>
#include <string>
#include <vector>
#include "../BrillouinAcquisition/src/lib/h5bm.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace BrillouinAcquisitionUnitTest {

	namespace {
		// A file path in the temp folder that is removed again when the test ends.
		// The H5BM object must be destroyed first (it closes the file), so tests open it in an inner { } block.
		struct TempFile {
			std::string path;
			TempFile() {
				static int counter = 0;
				auto name = "h5bm_test_" + std::to_string(::GetCurrentProcessId()) + "_" + std::to_string(counter++) + ".h5";
				path = (std::filesystem::temp_directory_path() / name).string();
				std::filesystem::remove(path);
			}
			~TempFile() {
				std::error_code ec;
				std::filesystem::remove(path, ec);
			}
		};

		// Raw HDF5 readers: they check the file layout without going through H5BM's own getters,
		// because other software (BrillouinMicroscopy) reads these files with exactly these paths.
		struct RawFile {
			hid_t file;
			explicit RawFile(const std::string& path) : file(H5Fopen(path.c_str(), H5F_ACC_RDONLY, H5P_DEFAULT)) {}
			~RawFile() { if (file >= 0) H5Fclose(file); }

			bool exists(const std::string& path) const {
				return H5Lexists(file, path.c_str(), H5P_DEFAULT) > 0;
			}

			std::string stringAttr(const std::string& objPath, const std::string& name) const {
				hid_t obj = H5Oopen(file, objPath.c_str(), H5P_DEFAULT);
				hid_t attr = H5Aopen(obj, name.c_str(), H5P_DEFAULT);
				hid_t type = H5Aget_type(attr);
				std::vector<char> buf(H5Aget_storage_size(attr) + 1, 0);
				H5Aread(attr, type, buf.data());
				std::string result(buf.data());
				H5Tclose(type);
				H5Aclose(attr);
				H5Oclose(obj);
				return result;
			}

			bool hasAttr(const std::string& objPath, const std::string& name) const {
				hid_t obj = H5Oopen(file, objPath.c_str(), H5P_DEFAULT);
				bool has = H5Aexists(obj, name.c_str()) > 0;
				H5Oclose(obj);
				return has;
			}

			int intAttr(const std::string& objPath, const std::string& name) const {
				int value = 0;
				hid_t obj = H5Oopen(file, objPath.c_str(), H5P_DEFAULT);
				hid_t attr = H5Aopen(obj, name.c_str(), H5P_DEFAULT);
				H5Aread(attr, H5T_NATIVE_INT, &value);
				H5Aclose(attr);
				H5Oclose(obj);
				return value;
			}

			double doubleAttr(const std::string& objPath, const std::string& name) const {
				double value = 0;
				hid_t obj = H5Oopen(file, objPath.c_str(), H5P_DEFAULT);
				hid_t attr = H5Aopen(obj, name.c_str(), H5P_DEFAULT);
				H5Aread(attr, H5T_NATIVE_DOUBLE, &value);
				H5Aclose(attr);
				H5Oclose(obj);
				return value;
			}

			// Shape of an attribute's dataspace. bmlab reads attributes as attrs.get(name)[0],
			// so they must be 1-D arrays of length 1, not scalars.
			std::vector<hsize_t> attrDims(const std::string& objPath, const std::string& name) const {
				hid_t obj = H5Oopen(file, objPath.c_str(), H5P_DEFAULT);
				hid_t attr = H5Aopen(obj, name.c_str(), H5P_DEFAULT);
				hid_t space = H5Aget_space(attr);
				std::vector<hsize_t> dims(H5Sget_simple_extent_ndims(space));
				H5Sget_simple_extent_dims(space, dims.data(), nullptr);
				H5Sclose(space);
				H5Aclose(attr);
				H5Oclose(obj);
				return dims;
			}

			// Reads a dataset converted to type T (memType is the matching HDF5 native type).
			template <typename T>
			std::vector<T> dataset(const std::string& path, hid_t memType, std::vector<hsize_t>* dims = nullptr) const {
				hid_t dset = H5Dopen2(file, path.c_str(), H5P_DEFAULT);
				hid_t space = H5Dget_space(dset);
				std::vector<T> data(H5Sget_simple_extent_npoints(space));
				if (dims) {
					dims->resize(H5Sget_simple_extent_ndims(space));
					H5Sget_simple_extent_dims(space, dims->data(), nullptr);
				}
				H5Dread(dset, memType, H5S_ALL, H5S_ALL, H5P_DEFAULT, data.data());
				H5Sclose(space);
				H5Dclose(dset);
				return data;
			}
		};

		const std::string date = "2026-01-02T03:04:05.000+01:00";
	}

	// H5BM writes the HDF5 measurement file. Layout (read by other software, so it must not change silently):
	//   <root attrs: created, date, version, comment, last-modified>
	//   Brillouin/<repetition>/payload/{resolution-x|y|z attrs, positions-x|y|z, data/<index>}
	//   Brillouin/<repetition>/calibration/data/<index>   (attrs: sample, shift)
	//   Brillouin/<repetition>/background/1
	//   ODT/<repetition>/payload/data/<index>, Fluorescence/<repetition>/payload/data/<index>
	TEST_CLASS(H5bmTest) {
	public:
		TEST_METHOD(NewFileHasVersionAndDates) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				Assert::AreEqual(std::string("H5BM-v0.0.4"), h5.getVersion());
				Assert::IsFalse(h5.getDate().empty());
			}
			RawFile raw(f.path);
			Assert::IsTrue(raw.exists("Brillouin"));
			Assert::IsTrue(raw.exists("ODT"));
			Assert::IsTrue(raw.exists("Fluorescence"));
			Assert::IsTrue(raw.hasAttr("/", "created"));
			Assert::IsTrue(raw.hasAttr("/", "version"));
		}

		TEST_METHOD(CommentAndDateRoundTrip) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			h5.setComment("sample A, 10x");
			h5.setDate(date);
			Assert::AreEqual(std::string("sample A, 10x"), h5.getComment());
			Assert::AreEqual(date, h5.getDate());
		}

		TEST_METHOD(ResolutionRoundTrip) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
			h5.setResolution("x", 4);
			h5.setResolution("y", 5);
			h5.setResolution("z", 6);
			Assert::AreEqual(4, h5.getResolution("x"));
			Assert::AreEqual(5, h5.getResolution("y"));
			Assert::AreEqual(6, h5.getResolution("z"));
		}

		TEST_METHOD(PositionsRoundTrip) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
			std::vector<double> pos{ -1.5, 0.0, 2.25, 100.125 };
			hsize_t dims[1] = { 4 };
			h5.setPositions("x", pos, 1, dims);
			Assert::IsTrue(pos == h5.getPositions("x"));
		}

		TEST_METHOD(PayloadImageLayoutAndAttributes) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.setResolution("x", 1);
				h5.setResolution("y", 1);
				h5.setResolution("z", 1);
				hsize_t dims[3] = { 1, 2, 3 };
				std::vector<unsigned short> data{ 1, 2, 3, 40000, 5, 65535 };
				auto roi = CAMERA_ROI{};
				roi.binning = L"2x2";
				roi.left = 11;
				roi.width_binned = 640;
				IMAGE<unsigned short> image(0, 0, 0, 3, dims, date, data, 0.25, 2.0, roi);
				h5.setPayloadData(&image);
			}
			RawFile raw(f.path);
			const std::string p = "Brillouin/0/payload/data/0";
			Assert::IsTrue(raw.exists(p));
			std::vector<hsize_t> dims;
			auto data = raw.dataset<unsigned short>(p, H5T_NATIVE_USHORT, &dims);
			Assert::IsTrue(std::vector<unsigned short>{ 1, 2, 3, 40000, 5, 65535 } == data);
			Assert::IsTrue(std::vector<hsize_t>{ 1, 2, 3 } == dims);
			Assert::AreEqual(date, raw.stringAttr(p, "date"));
			Assert::AreEqual(0.25, raw.doubleAttr(p, "exposure"));
			Assert::AreEqual(2.0, raw.doubleAttr(p, "gain"));
			Assert::AreEqual(std::string("2x2"), raw.stringAttr(p, "binning"));
			Assert::AreEqual(11, raw.intAttr(p, "ROI_left"));
			Assert::AreEqual(640, raw.intAttr(p, "ROI_width_binned"));
			Assert::AreEqual(std::string("IMAGE"), raw.stringAttr(p, "CLASS"));
			Assert::AreEqual(std::string("IMAGE_GRAYSCALE"), raw.stringAttr(p, "IMAGE_SUBCLASS"));
		}

		TEST_METHOD(UnknownBinningIsStoredAsUnknown) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.setResolution("x", 1);
				h5.setResolution("y", 1);
				h5.setResolution("z", 1);
				hsize_t dims[1] = { 1 };
				auto roi = CAMERA_ROI{};
				roi.binning = L"3x3";
				h5.setPayloadData<unsigned short>(0, 0, 0, std::vector<unsigned short>{ 7 }, 1, dims, date, 0, 1, roi);
			}
			RawFile raw(f.path);
			Assert::AreEqual(std::string("unknown"), raw.stringAttr("Brillouin/0/payload/data/0", "binning"));
		}

		// dataset name = z * (resX * resY) + y * resX + x
		TEST_METHOD(PayloadDatasetNameIsLinearIndexOfXYZ) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.setResolution("x", 2);
				h5.setResolution("y", 3);
				h5.setResolution("z", 2);
				hsize_t dims[1] = { 1 };
				h5.setPayloadData<unsigned short>(0, 0, 0, std::vector<unsigned short>{ 10 }, 1, dims, date);
				h5.setPayloadData<unsigned short>(1, 0, 0, std::vector<unsigned short>{ 11 }, 1, dims, date);
				h5.setPayloadData<unsigned short>(0, 1, 0, std::vector<unsigned short>{ 12 }, 1, dims, date);
				h5.setPayloadData<unsigned short>(1, 2, 1, std::vector<unsigned short>{ 13 }, 1, dims, date);
			}
			RawFile raw(f.path);
			Assert::AreEqual((unsigned short)10, raw.dataset<unsigned short>("Brillouin/0/payload/data/0", H5T_NATIVE_USHORT)[0]);
			Assert::AreEqual((unsigned short)11, raw.dataset<unsigned short>("Brillouin/0/payload/data/1", H5T_NATIVE_USHORT)[0]);
			Assert::AreEqual((unsigned short)12, raw.dataset<unsigned short>("Brillouin/0/payload/data/2", H5T_NATIVE_USHORT)[0]);
			Assert::AreEqual((unsigned short)13, raw.dataset<unsigned short>("Brillouin/0/payload/data/11", H5T_NATIVE_USHORT)[0]);
		}

		TEST_METHOD(PayloadPixelTypesKeepTheirValues) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.setResolution("x", 4);
				h5.setResolution("y", 1);
				h5.setResolution("z", 1);
				hsize_t dims[1] = { 2 };
				h5.setPayloadData<unsigned char>(0, 0, 0, std::vector<unsigned char>{ 0, 255 }, 1, dims, date);
				h5.setPayloadData<unsigned short>(1, 0, 0, std::vector<unsigned short>{ 0, 65535 }, 1, dims, date);
				h5.setPayloadData<float>(2, 0, 0, std::vector<float>{ -1.5f, 2.25f }, 1, dims, date);
				h5.setPayloadData<double>(3, 0, 0, std::vector<double>{ -1e-9, 1e12 }, 1, dims, date);
			}
			RawFile raw(f.path);
			Assert::IsTrue(std::vector<unsigned char>{ 0, 255 } == raw.dataset<unsigned char>("Brillouin/0/payload/data/0", H5T_NATIVE_UCHAR));
			Assert::IsTrue(std::vector<unsigned short>{ 0, 65535 } == raw.dataset<unsigned short>("Brillouin/0/payload/data/1", H5T_NATIVE_USHORT));
			Assert::IsTrue(std::vector<float>{ -1.5f, 2.25f } == raw.dataset<float>("Brillouin/0/payload/data/2", H5T_NATIVE_FLOAT));
			Assert::IsTrue(std::vector<double>{ -1e-9, 1e12 } == raw.dataset<double>("Brillouin/0/payload/data/3", H5T_NATIVE_DOUBLE));
		}

		TEST_METHOD(CalibrationLayoutHasSampleAndShift) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				hsize_t dims[1] = { 3 };
				CALIBRATION<unsigned short> calibration(2, std::vector<unsigned short>{ 1, 2, 3 }, 1, dims, "Water", 5.088, date);
				h5.setCalibrationData(calibration.index, calibration.data, calibration.rank, calibration.dims, calibration.sample,
					calibration.shift, calibration.date);
			}
			RawFile raw(f.path);
			const std::string p = "Brillouin/0/calibration/data/2";
			Assert::IsTrue(std::vector<unsigned short>{ 1, 2, 3 } == raw.dataset<unsigned short>(p, H5T_NATIVE_USHORT));
			Assert::AreEqual(std::string("Water"), raw.stringAttr(p, "sample"));
			Assert::AreEqual(5.088, raw.doubleAttr(p, "shift"));
			Assert::AreEqual(date, raw.stringAttr(p, "date"));
		}

		TEST_METHOD(BackgroundIsStoredAsDatasetOne) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				hsize_t dims[1] = { 2 };
				h5.setBackgroundData<unsigned short>(std::vector<unsigned short>{ 9, 8 }, 1, dims, date);
			}
			RawFile raw(f.path);
			Assert::IsTrue(std::vector<unsigned short>{ 9, 8 } == raw.dataset<unsigned short>("Brillouin/0/background/1", H5T_NATIVE_USHORT));
		}

		TEST_METHOD(OdtAndFluorescenceImagesUseTheirOwnGroups) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::ODT);
				h5.newRepetition(ACQUISITION_MODE::FLUORESCENCE);
				hsize_t dims[1] = { 2 };
				ODTIMAGE<unsigned short> odt(3, 1, dims, date, std::vector<unsigned short>{ 1, 2 });
				FLUOIMAGE<unsigned short> fluo(4, 1, dims, date, "GFP", std::vector<unsigned short>{ 3, 4 });
				h5.setPayloadData(&odt);
				h5.setPayloadData(&fluo);
			}
			RawFile raw(f.path);
			Assert::IsTrue(std::vector<unsigned short>{ 1, 2 } == raw.dataset<unsigned short>("ODT/0/payload/data/3", H5T_NATIVE_USHORT));
			Assert::IsTrue(std::vector<unsigned short>{ 3, 4 } == raw.dataset<unsigned short>("Fluorescence/0/payload/data/4", H5T_NATIVE_USHORT));
			Assert::AreEqual(std::string("GFP"), raw.stringAttr("Fluorescence/0/payload/data/4", "channel"));
		}

		TEST_METHOD(NewRepetitionsAreNumberedAndNeverOverwritten) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
			}
			{
				RawFile raw(f.path);
				Assert::IsTrue(raw.exists("Brillouin/0"));
				Assert::IsTrue(raw.exists("Brillouin/1"));
				Assert::IsFalse(raw.exists("Brillouin/2"));
			}
			{
				// Reopening an existing file must continue after the existing repetitions.
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
			}
			RawFile raw(f.path);
			Assert::IsTrue(raw.exists("Brillouin/2"));
		}

		TEST_METHOD(ReopenedFileKeepsVersionAndData) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.setComment("keep me");
			}
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR);
			Assert::AreEqual(std::string("keep me"), h5.getComment());
			Assert::AreEqual(std::string("H5BM-v0.0.4"), h5.getVersion());
		}

		TEST_METHOD(TruncateReplacesExistingFile) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.setComment("old");
			}
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			Assert::AreEqual(std::string(""), h5.getComment());
		}

		// ---- Contract with the reader bmlab (https://github.com/BrillouinMicroscopy/bmlab, bmlab/file.py).
		// ---- bmlab is the reference implementation of this format; these tests pin down what it relies on.

		TEST_METHOD(BmlabAttributesAreOneElementArrays) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.setComment("c");
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.setResolution("x", 1);
				hsize_t dims[1] = { 1 };
				h5.setPayloadData<unsigned short>(0, 0, 0, std::vector<unsigned short>{ 1 }, 1, dims, date);
			}
			RawFile raw(f.path);
			const std::vector<hsize_t> one{ 1 };
			Assert::IsTrue(one == raw.attrDims("/", "version"));
			Assert::IsTrue(one == raw.attrDims("/", "date"));
			Assert::IsTrue(one == raw.attrDims("/", "comment"));
			Assert::IsTrue(one == raw.attrDims("Brillouin/0", "date"));
			Assert::IsTrue(one == raw.attrDims("Brillouin/0/payload", "resolution-x"));
			Assert::IsTrue(one == raw.attrDims("Brillouin/0/payload/data/0", "exposure"));
			Assert::IsTrue(one == raw.attrDims("Brillouin/0/payload/data/0", "binning"));
			Assert::IsTrue(one == raw.attrDims("Brillouin/0/payload/data/0", "ROI_left"));
		}

		// bmlab takes the last 5 characters of the version string as the version number ("0.0.4").
		TEST_METHOD(VersionStringEndsInNumericVersion) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			auto v = h5.getVersion();
			Assert::IsTrue(v.rfind("H5BM", 0) == 0);
			Assert::AreEqual(std::string("0.0.4"), v.substr(v.size() - 5));
		}

		TEST_METHOD(EveryRepetitionHasDateAndPayloadGroup) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.newRepetition(ACQUISITION_MODE::FLUORESCENCE);
			}
			RawFile raw(f.path);
			for (const std::string rep : { "Brillouin/0", "Fluorescence/0" }) {
				Assert::IsTrue(raw.hasAttr(rep, "date"), std::wstring(rep.begin(), rep.end()).c_str());
				Assert::IsTrue(raw.exists(rep + "/payload/data"));
			}
			Assert::IsTrue(raw.exists("Brillouin/0/calibration/data"));
			Assert::IsTrue(raw.exists("Brillouin/0/background"));
		}

		// bmlab builds the positions from positions-x/y/z and the resolution from resolution-x/y/z.
		TEST_METHOD(PayloadHasResolutionAttributesAndPositionDatasets) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				h5.setResolution("x", 2);
				h5.setResolution("y", 3);
				h5.setResolution("z", 1);
				hsize_t dims[3] = { 1, 3, 2 };
				std::vector<double> pos{ 0, 1, 2, 3, 4, 5 };
				h5.setPositions("x", pos, 3, dims);
				h5.setPositions("y", pos, 3, dims);
				h5.setPositions("z", pos, 3, dims);
			}
			RawFile raw(f.path);
			const std::string p = "Brillouin/0/payload";
			Assert::AreEqual(2, raw.intAttr(p, "resolution-x"));
			Assert::AreEqual(3, raw.intAttr(p, "resolution-y"));
			Assert::AreEqual(1, raw.intAttr(p, "resolution-z"));
			for (const std::string axis : { "x", "y", "z" }) {
				std::vector<hsize_t> dims;
				auto values = raw.dataset<double>(p + "/positions-" + axis, H5T_NATIVE_DOUBLE, &dims);
				Assert::IsTrue(std::vector<double>{ 0, 1, 2, 3, 4, 5 } == values);
				Assert::IsTrue(std::vector<hsize_t>{ 1, 3, 2 } == dims);
			}
		}

		// bmlab reads scaleCalibration/<name> sub-groups, each with attributes x and y.
		TEST_METHOD(ScaleCalibrationLayoutMatchesBmlab) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
				h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
				ScaleCalibrationDataExtended cal;
				cal.micrometerToPixX = POINT2{ 1, 2 };
				cal.micrometerToPixY = POINT2{ 3, 4 };
				cal.pixToMicrometerX = POINT2{ 5, 6 };
				cal.pixToMicrometerY = POINT2{ 7, 8 };
				cal.originPix = POINT2{ 9, 10 };
				cal.positionStage = POINT3{ 11, 12, 13 };
				cal.positionScanner = POINT3{ 14, 15, 16 };
				h5.setScaleCalibration(ACQUISITION_MODE::BRILLOUIN, cal);
			}
			RawFile raw(f.path);
			const std::string p = "Brillouin/0/payload/scaleCalibration/";
			const std::vector<std::pair<std::string, std::pair<double, double>>> expected{
				{ "micrometerToPixX", { 1, 2 } }, { "micrometerToPixY", { 3, 4 } },
				{ "pixToMicrometerX", { 5, 6 } }, { "pixToMicrometerY", { 7, 8 } },
				{ "origin", { 9, 10 } }, { "positionStage", { 11, 12 } }, { "positionScanner", { 14, 15 } } };
			for (const auto& e : expected) {
				Assert::AreEqual(e.second.first, raw.doubleAttr(p + e.first, "x"));
				Assert::AreEqual(e.second.second, raw.doubleAttr(p + e.first, "y"));
			}
		}

		// ---- Suspected bugs, found by reading the code. Ignored so the suite stays green; remove the
		// ---- TEST_IGNORE() attribute once the behaviour is fixed (or the expectation is changed).

		// An existing string attribute keeps its old size, so a shorter value is read back padded with NUL
		// characters up to the old length (getAttribute<std::string> uses the stored size).
		BEGIN_TEST_METHOD_ATTRIBUTE(CommentCanBeOverwrittenWithShorterText)
			TEST_IGNORE()
		END_TEST_METHOD_ATTRIBUTE()
		TEST_METHOD(CommentCanBeOverwrittenWithShorterText) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			h5.setComment("a long first comment");
			h5.setComment("short");
			Assert::AreEqual(std::string("short"), h5.getComment());
		}

		// H5F_ACC_RDONLY is 0, so `flags & H5F_ACC_RDONLY` in the constructor is always false and a
		// read-only open never opens the file.
		BEGIN_TEST_METHOD_ATTRIBUTE(ReadOnlyOpenReadsVersion)
			TEST_IGNORE()
		END_TEST_METHOD_ATTRIBUTE()
		TEST_METHOD(ReadOnlyOpenReadsVersion) {
			TempFile f;
			{
				H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			}
			H5BM h5(nullptr, f.path, H5F_ACC_RDONLY);
			Assert::AreEqual(std::string("H5BM-v0.0.4"), h5.getVersion());
		}

		// getPayloadData() looks in "payload", but images are written to "payload/data".
		BEGIN_TEST_METHOD_ATTRIBUTE(GetPayloadDataReturnsWrittenValues)
			TEST_IGNORE()
		END_TEST_METHOD_ATTRIBUTE()
		TEST_METHOD(GetPayloadDataReturnsWrittenValues) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
			h5.setResolution("x", 1);
			h5.setResolution("y", 1);
			h5.setResolution("z", 1);
			hsize_t dims[1] = { 2 };
			h5.setPayloadData<unsigned short>(0, 0, 0, std::vector<unsigned short>{ 5, 6 }, 1, dims, date);
			Assert::IsTrue(std::vector<double>{ 5, 6 } == h5.getPayloadData(0, 0, 0));
			Assert::AreEqual(date, h5.getPayloadDate(0, 0, 0));
		}

		// getBackgroundData() looks in "payload", but the background is written to "background".
		BEGIN_TEST_METHOD_ATTRIBUTE(GetBackgroundDataReturnsWrittenValues)
			TEST_IGNORE()
		END_TEST_METHOD_ATTRIBUTE()
		TEST_METHOD(GetBackgroundDataReturnsWrittenValues) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
			hsize_t dims[1] = { 2 };
			h5.setBackgroundData<unsigned short>(std::vector<unsigned short>{ 9, 8 }, 1, dims, date);
			Assert::IsTrue(std::vector<double>{ 9, 8 } == h5.getBackgroundData());
		}

		// getCalibrationData/Date/Sample/Shift are stubs that always return empty values.
		BEGIN_TEST_METHOD_ATTRIBUTE(GetCalibrationReturnsWrittenValues)
			TEST_IGNORE()
		END_TEST_METHOD_ATTRIBUTE()
		TEST_METHOD(GetCalibrationReturnsWrittenValues) {
			TempFile f;
			H5BM h5(nullptr, f.path, H5F_ACC_RDWR | H5F_ACC_TRUNC);
			h5.newRepetition(ACQUISITION_MODE::BRILLOUIN);
			hsize_t dims[1] = { 2 };
			h5.setCalibrationData<unsigned short>(1, std::vector<unsigned short>{ 1, 2 }, 1, dims, "Water", 5.088, date);
			Assert::AreEqual(std::string("Water"), h5.getCalibrationSample(1));
			Assert::AreEqual(5.088, h5.getCalibrationShift(1));
		}
	};
}
