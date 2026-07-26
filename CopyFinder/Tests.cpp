
#include "gtest/gtest.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
import CopyFinderModule;

namespace
{
	// RAII helper: an isolated, uniquely-named temp directory removed on scope exit.
	// Isolation matters here because several of the functions under test
	// (ListAllDuplicates, RenameFiles, SearchFiles) scan/mutate whatever directory
	// they're pointed at, so sharing a directory across tests would make them
	// interfere with each other.
	class TempDir
	{
	  public:
		TempDir() : path_(MakeUniquePath())
		{
			std::filesystem::create_directories(path_);
		}

		~TempDir()
		{
			std::error_code ec;
			std::filesystem::remove_all(path_, ec);
		}

		TempDir(const TempDir&) = delete;
		TempDir& operator=(const TempDir&) = delete;

		const std::filesystem::path& path() const
		{
			return path_;
		}
		std::string string() const
		{
			return path_.string();
		}

	  private:
		static std::filesystem::path MakeUniquePath()
		{
			static std::atomic<long long> counter{0};
			const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
			return std::filesystem::temp_directory_path() /
				   ("copyfinder_test_" + std::to_string(stamp) + "_" + std::to_string(counter.fetch_add(1)));
		}

		std::filesystem::path path_;
	};

	void WriteFile(const std::filesystem::path& path, const std::string& content)
	{
		std::ofstream out(path, std::ios::binary);
		out << content;
	}

	std::string ReadFile(const std::filesystem::path& path)
	{
		std::ifstream in(path, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	}

	std::set<std::string> ListNames(const std::filesystem::path& dir)
	{
		std::set<std::string> names;
		for (const auto& entry : std::filesystem::directory_iterator(dir))
			names.insert(entry.path().filename().string());
		return names;
	}

	// Redirects std::cout for the lifetime of the object so tests can assert on
	// console output from functions that don't return their results.
	class CoutCapture
	{
	  public:
		CoutCapture() : old_(std::cout.rdbuf(buffer_.rdbuf())) {}

		~CoutCapture()
		{
			std::cout.rdbuf(old_);
		}

		CoutCapture(const CoutCapture&) = delete;
		CoutCapture& operator=(const CoutCapture&) = delete;

		std::string str() const
		{
			return buffer_.str();
		}

	  private:
		std::ostringstream buffer_;
		std::streambuf* old_;
	};
} // namespace

TEST(GetFileExtensionTest, Test1)
{
	const std::string file = R"(C:\Users\User\Desktop\file.txt)";
	const std::string expected = ".txt";
	const std::string result = GetFileExtension(file);
	EXPECT_EQ(expected, result);
}

TEST(GetFileExtensionTest, Test2)
{
	const std::string file = R"(C:\Users\User\Desktop\file.obj)";
	const std::string expected = ".obj";
	const std::string result = GetFileExtension(file);
	EXPECT_EQ(expected, result);
}

TEST(GetFileExtensionTest, Test3)
{
	const std::string file = R"(C:\Users\User\Desktop\file.image.jpeg)";
	const std::string expected = ".jpeg";
	const std::string result = GetFileExtension(file);
	EXPECT_EQ(expected, result);
}

TEST(GetFileExtensionTest, Test4)
{
	const std::string file = R"(C:\Users\User\Desktop\file)";
	const std::string expected{""};
	const std::string result = GetFileExtension(file);
	EXPECT_EQ(expected, result);
}

TEST(GetRFile, Test5)
{
	const std::string file = R"(.\RandomFileForTestingNotExisting.txt)";
	bool result = DeleteFile(file);
	EXPECT_FALSE(result);
}

TEST(GetRFile, Test6)
{
	const std::string file = "./RandomFileForTesting.txt";
	std::ofstream out(file);
	out.close();
	bool result = DeleteFile(file);

	EXPECT_TRUE(result);
}

TEST(Compare, Test7)
{
	const std::string file = "./RandomFileForCompare.txt";
	std::ofstream out(file);
	if (out)
	{
		out.close();
		bool result = CompareFile(file, file);
		remove(file.c_str());
		EXPECT_TRUE(result);
	}
	else
	{
		FAIL();
	}
}

TEST(Compare, Test8)
{
	const std::string file1 = "RandomFileForCompare1.txt";
	const std::string file2 = "RandomFileForCompare2.txt";
	std::ofstream out(file1, std::ios::out);
	std::ofstream out2(file2, std::ios::out);
	if (out.is_open() && out2.is_open())
	{
		out << "Hello";
		out2 << "Hello123";
		out.close();
		out2.close();
		bool result = CompareFile(file1, file2);
		if (remove(file1.c_str()) != 0)
			FAIL();
		if (remove(file2.c_str()) != 0)
			FAIL();
		EXPECT_FALSE(result);
	}
	else
	{
		FAIL();
	}
}

TEST(Compare, Test9)
{
	const std::string file1 = "RandomFileForCompare1.txt";
	const std::string file2 = "RandomFileForCompare2.txt";
	std::ofstream out(file1, std::ios::out);
	std::ofstream out2(file2, std::ios::out);
	if (out.is_open() && out2.is_open())
	{
		out << "Hello123444";
		out2 << "Hello123444";
		out.close();
		out2.close();
		bool result = CompareFile(file1, file2);
		if (remove(file1.c_str()) != 0)
			FAIL();
		if (remove(file2.c_str()) != 0)
			FAIL();
		EXPECT_TRUE(result);
	}
	else
	{
		FAIL();
	}
}

TEST(ListAllDuplicatesTest, FindsAndDeletesDuplicatePair)
{
	TempDir dir;
	WriteFile(dir.path() / "a.txt", "hello world");
	WriteFile(dir.path() / "b.txt", "hello world");
	WriteFile(dir.path() / "c.txt", "different content");

	const std::unordered_map<std::string, bool> extensions{{".txt", true}};
	ListAllDuplicates(extensions, false, dir.string());

	const auto copiesFile = dir.path() / ".txt_copies.txt";
	ASSERT_TRUE(std::filesystem::exists(copiesFile));

	const std::string content = ReadFile(copiesFile);
	EXPECT_NE(content.find("a.txt"), std::string::npos);
	EXPECT_NE(content.find("b.txt"), std::string::npos);
	EXPECT_EQ(content.find("c.txt"), std::string::npos);

	DeleteAllCopies();

	const bool aExists = std::filesystem::exists(dir.path() / "a.txt");
	const bool bExists = std::filesystem::exists(dir.path() / "b.txt");
	EXPECT_NE(aExists, bExists) << "exactly one of the duplicate pair should have been deleted";
	EXPECT_TRUE(std::filesystem::exists(dir.path() / "c.txt"));
}

TEST(ListAllDuplicatesTest, NoDuplicatesProducesEmptyCopiesFile)
{
	TempDir dir;
	WriteFile(dir.path() / "a.txt", "hello world");
	WriteFile(dir.path() / "b.txt", "different content");

	const std::unordered_map<std::string, bool> extensions{{".txt", true}};
	ListAllDuplicates(extensions, false, dir.string());

	const auto copiesFile = dir.path() / ".txt_copies.txt";
	ASSERT_TRUE(std::filesystem::exists(copiesFile));
	EXPECT_EQ(ReadFile(copiesFile).find("has copies"), std::string::npos);

	DeleteAllCopies();
	EXPECT_TRUE(std::filesystem::exists(dir.path() / "a.txt"));
	EXPECT_TRUE(std::filesystem::exists(dir.path() / "b.txt"));
}

TEST(ListAllDuplicatesTest, OnlyScansRequestedExtensions)
{
	TempDir dir;
	WriteFile(dir.path() / "a.txt", "same");
	WriteFile(dir.path() / "b.txt", "same");
	WriteFile(dir.path() / "a.dat", "same");
	WriteFile(dir.path() / "b.dat", "same");

	const std::unordered_map<std::string, bool> extensions{{".txt", true}};
	ListAllDuplicates(extensions, false, dir.string());

	EXPECT_TRUE(std::filesystem::exists(dir.path() / ".txt_copies.txt"));
	EXPECT_FALSE(std::filesystem::exists(dir.path() / ".dat_copies.txt"));

	DeleteAllCopies();
}

// Regression test for the known data race in ThreadHelper (see CLAUDE.md):
// every extension is scanned on its own std::thread, and all of them write
// into the same unordered_map (copiesOfElems) via operator[] with no
// synchronization. This isn't a theoretical concern - running this stress
// test with the "DISABLED_" prefix removed reliably crashes the process
// (access violation, verified during dev/01) after several iterations, no
// ThreadSanitizer required. It's left DISABLED_ so the default test run
// stays green; dev/05 should remove the prefix once the race is fixed, at
// which point this becomes the regression guard proving it stays fixed.
TEST(ListAllDuplicatesTest, DISABLED_ConcurrentExtensionScanStressTest)
{
	TempDir dir;
	constexpr int extensionCount = 12;
	constexpr int filesPerExtension = 6;

	std::unordered_map<std::string, bool> extensions;
	for (int e = 0; e < extensionCount; ++e)
	{
		const std::string ext = "." + std::to_string(e);
		extensions[ext] = true;
		for (int f = 0; f < filesPerExtension; ++f)
		{
			const std::string name = "file" + std::to_string(f) + ext;
			// Every even-numbered file in a group is an exact duplicate of the others.
			WriteFile(dir.path() / name, (f % 2 == 0) ? "duplicate-content" : ("unique-" + std::to_string(f)));
		}
	}

	for (int iteration = 0; iteration < 20; ++iteration)
	{
		ListAllDuplicates(extensions, false, dir.string());
		DeleteAllCopies();

		// Recreate whichever duplicates just got deleted so the next iteration
		// has the same shape of work to do.
		for (int e = 0; e < extensionCount; ++e)
		{
			const std::string ext = "." + std::to_string(e);
			for (int f = 0; f < filesPerExtension; f += 2)
			{
				const auto namePath = dir.path() / ("file" + std::to_string(f) + ext);
				if (!std::filesystem::exists(namePath))
					WriteFile(namePath, "duplicate-content");
			}
		}
	}

	SUCCEED();
}

TEST(RenameFilesTest, RenamesAllFilesWithPrefix)
{
	TempDir dir;
	WriteFile(dir.path() / "x1.dat", "1");
	WriteFile(dir.path() / "x2.dat", "2");
	WriteFile(dir.path() / "x3.dat", "3");

	RenameFiles(dir.string(), "renamed_");

	const std::set<std::string> expected{"renamed_1.dat", "renamed_2.dat", "renamed_3.dat"};
	EXPECT_EQ(ListNames(dir.path()), expected);
}

TEST(RenameFilesTest, OnlyRenamesFilesMatchingExtension)
{
	TempDir dir;
	WriteFile(dir.path() / "x1.dat", "1");
	WriteFile(dir.path() / "x2.dat", "2");
	WriteFile(dir.path() / "keep.txt", "keep");

	RenameFiles(dir.string(), "renamed_", ".dat");

	const std::set<std::string> expected{"renamed_1.dat", "renamed_2.dat", "keep.txt"};
	EXPECT_EQ(ListNames(dir.path()), expected);
}

// Documents current behavior: fileCounter (which drives the nth-file check) is
// incremented for every file that matches the extension filter, and whenever
// it's an exact multiple of nthToBeRemoved that file is deleted instead of
// renamed. With 4 files and nthToBeRemoved=2, exactly half survive.
TEST(RenameFilesTest, NthFileIsDeletedInsteadOfRenamed)
{
	TempDir dir;
	WriteFile(dir.path() / "x1.dat", "1");
	WriteFile(dir.path() / "x2.dat", "2");
	WriteFile(dir.path() / "x3.dat", "3");
	WriteFile(dir.path() / "x4.dat", "4");

	RenameFiles(dir.string(), "renamed_", "", 2);

	const auto resultNames = ListNames(dir.path());
	EXPECT_EQ(resultNames.size(), 2u);
	for (const auto& name : resultNames)
		EXPECT_TRUE(name.starts_with("renamed_")) << name;
}

TEST(SearchFilesTest, PrefixMatchIsCaseInsensitive)
{
	TempDir dir;
	WriteFile(dir.path() / "Alpha.txt", "x");
	WriteFile(dir.path() / "betaAlpha.txt", "x");

	CoutCapture capture;
	SearchFiles(dir.string(), "alpha", "", "");
	const std::string output = capture.str();

	EXPECT_NE(output.find("Alpha.txt"), std::string::npos);
	EXPECT_EQ(output.find("betaAlpha.txt"), std::string::npos);
}

TEST(SearchFilesTest, InfixMatchFindsSubstringAnywhere)
{
	TempDir dir;
	WriteFile(dir.path() / "Alpha.txt", "x");
	WriteFile(dir.path() / "betaAlphaGamma.txt", "x");
	WriteFile(dir.path() / "zzz.txt", "x");

	CoutCapture capture;
	SearchFiles(dir.string(), "", "", "alpha");
	const std::string output = capture.str();

	EXPECT_NE(output.find("Alpha.txt"), std::string::npos);
	EXPECT_NE(output.find("betaAlphaGamma.txt"), std::string::npos);
	EXPECT_EQ(output.find("zzz.txt"), std::string::npos);
}

// Documents a known bug (tracked in CLAUDE.md): the suffix-lowercasing loop
// iterates over the still-empty destination string instead of the source
// `suffix` parameter, so `lowerSuffix` never gets populated and any non-empty
// suffix filter excludes every file. This test locks in that (broken) current
// behavior on purpose; when the bug is fixed, this test must be rewritten to
// assert the file IS found.
TEST(SearchFilesTest, SuffixFilterCurrentlyMatchesNothing)
{
	TempDir dir;
	WriteFile(dir.path() / "report.txt", "x");

	CoutCapture capture;
	SearchFiles(dir.string(), "", "txt", "");
	EXPECT_TRUE(capture.str().empty());
}

TEST(PrintFilesTest, PrintsAllLoadedFilesWhenAtLeastTwoExist)
{
	TempDir dir;
	WriteFile(dir.path() / "a.txt", "hello");
	WriteFile(dir.path() / "b.txt", "world");

	// LoadAllFiles (unlike ListAllFiles) unconditionally clears and repopulates
	// the process-wide file cache, so this test doesn't depend on what earlier
	// tests left behind in it.
	LoadAllFiles(false, dir.string());

	CoutCapture capture;
	PrintFiles();
	const std::string output = capture.str();

	EXPECT_NE(output.find("a.txt"), std::string::npos);
	EXPECT_NE(output.find("b.txt"), std::string::npos);
}

// Documents a real design hazard (tracked in CLAUDE.md as global mutable
// state / dev/02 target): ListAllFiles only (re)scans when the shared,
// process-wide file cache is empty. Once anything has populated it, pointing
// ListAllFiles at a different directory is a silent no-op.
//
// dirA deliberately holds 2 files, not 1: PrintFiles has no bounds check
// (see the DISABLED_ regression test below) and would crash if the cache
// this test leaves behind only had a single entry. That crash is a separate,
// already-tracked bug - this test's job is only to demonstrate the caching
// no-op.
TEST(ListAllFilesTest, SkipsReloadWhenFilesAlreadyPopulated)
{
	TempDir dirA;
	WriteFile(dirA.path() / "a.txt", "hello");
	WriteFile(dirA.path() / "a2.txt", "hello2");
	LoadAllFiles(false, dirA.string());

	TempDir dirB;
	WriteFile(dirB.path() / "b.txt", "world");
	ListAllFiles(false, dirB.string());

	CoutCapture capture;
	PrintFiles();
	const std::string output = capture.str();

	EXPECT_NE(output.find("a.txt"), std::string::npos);
	EXPECT_EQ(output.find("b.txt"), std::string::npos);
}

// Regression test for a real crash bug (see CLAUDE.md): PrintFiles collects
// every loaded file into `filesElements` and then unconditionally indexes
// filesElements[0] and [1] to call CompareFile, with no check that at least
// two files were actually loaded. With fewer than two files this is an
// out-of-bounds vector access - verified during dev/01 to crash
// ("vector subscript out of range" / access violation), not just UB in
// theory. Left DISABLED_ so the default test run stays green; re-enable once
// PrintFiles gets a bounds check (dev/02, alongside the rest of its
// global-state cleanup).
TEST(PrintFilesTest, DISABLED_CrashesWithFewerThanTwoFilesLoaded)
{
	TempDir dir;
	WriteFile(dir.path() / "only.txt", "hello");
	LoadAllFiles(false, dir.string());

	PrintFiles();
}

int ResultRunTests()
{
	::testing::InitGoogleTest();
	return RUN_ALL_TESTS();
}