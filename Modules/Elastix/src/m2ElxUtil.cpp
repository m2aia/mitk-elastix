/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt for details.

===================================================================*/
#include <m2ElxConfig.h>
#include <m2ElxUtil.h>
#include <Poco/Environment.h>
#include <Poco/Pipe.h>
#include <Poco/PipeStream.h>
#include <Poco/Process.h>
#include <mitkException.h>
#include <sstream>
#ifdef _WIN32
#  include <windows.h>
#elif defined(__APPLE__)
#  include <mach-o/dyld.h>
#  include <climits>
#else
#  include <climits>
#  include <unistd.h>
#endif

std::string m2::ElxUtil::Executable(const std::string &name, std::string additionalSearchPath)
{
  std::string executableName = name;

#ifdef _WIN32
  if (executableName.size() < 4 || executableName.substr(executableName.size() - 4) != ".exe")
    executableName += ".exe";
#endif

  const std::string version_regex = name + "[a-z:\\s]+5\\.[0-9]+";

  // Directory of the running executable: installed packages ship elastix
  // in the same bin/ directory as the application.
  std::string execDir;
  {
#if defined(_WIN32)
    char buf[MAX_PATH] = {};
    if (GetModuleFileNameA(nullptr, buf, MAX_PATH))
      execDir = itksys::SystemTools::GetFilenamePath(std::string(buf));
#elif defined(__APPLE__)
    char buf[PATH_MAX] = {};
    uint32_t sz = sizeof(buf);
    if (_NSGetExecutablePath(buf, &sz) == 0)
      execDir = itksys::SystemTools::GetFilenamePath(std::string(buf));
#else
    char buf[PATH_MAX] = {};
    ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0)
      execDir = itksys::SystemTools::GetFilenamePath(std::string(buf, static_cast<size_t>(len)));
#endif
  }

  // Ordered list of directories to try (empty entries are skipped):
  // Windows: running-executable dir, additionalSearchPath
  // Others:  additionalSearchPath, running-executable dir
  // then:    compile-time Elastix_DIR (superbuild / dev build),
  //          ELASTIX_PATH environment variable, /opt/elastix/bin (Unix only)
  std::vector<std::string> searchDirs;
#ifdef _WIN32
  searchDirs.push_back(execDir);
  searchDirs.push_back(additionalSearchPath);
#else
  searchDirs.push_back(additionalSearchPath);
  searchDirs.push_back(execDir);
#endif

  // Compile-time path baked in via m2ElxConfig.h (set by CMake superbuild)
  if (std::string(Elastix_DIR) != "")
    searchDirs.push_back(Elastix_DIR);

  const char *elastixPath = std::getenv("ELASTIX_PATH");
  if (elastixPath && *elastixPath)
    searchDirs.push_back(elastixPath);

#ifndef _WIN32
  searchDirs.push_back("/opt/elastix/bin");
#endif

  std::ostringstream tried;
  for (const auto &dir : searchDirs)
  {
    if (dir.empty())
      continue;
    auto fullPath = m2::ElxUtil::JoinPath({dir, "/", executableName});
    MITK_INFO << "Trying Elastix path: " << fullPath;
    const bool exists = itksys::SystemTools::FileExists(fullPath, true);
    if (exists && m2::ElxUtil::CheckVersion(fullPath, version_regex))
      return fullPath;
    tried << "\n  " << fullPath << (exists ? "  (exists, but '--version' check failed)" : "  (not found)");
  }

  mitkThrow() << "Elastix executable '" << executableName << "' could not be found or did not run."
              << "\nTried:" << tried.str()
              << "\nIf the file exists but the check failed, it could not start (e.g. a missing DLL such as"
              << " ANNlib-5.2.dll next to it) or reported an unexpected version."
              << "\nPlease install Elastix or set the ELASTIX_PATH environment variable.";

  return "";
}

std::string m2::ElxUtil::run(const std::string &command, const std::vector<std::string> &args)
{
  std::ostringstream output;
  Poco::Pipe pipe;
  Poco::Process::Args processArgs(args.begin(), args.end());

  MITK_INFO << "Executing: " << command;
  MITK_INFO << "Arguments: ";
  for (const auto &arg : args)
  {
    MITK_INFO << arg << " ";
  }

#ifdef _WIN32
  // On Windows, execute the command directly (full path expected).
  Poco::ProcessHandle process = Poco::Process::launch(command, processArgs, nullptr, &pipe, &pipe);
#else
  // On Unix systems, set LD_LIBRARY_PATH for Elastix.
  Poco::Process::Env env;
  env["LD_LIBRARY_PATH"] = "/opt/elastix/lib";
  Poco::ProcessHandle process = Poco::Process::launch(command, processArgs, nullptr, &pipe, &pipe, env);
#endif

  Poco::PipeInputStream stream(pipe);
  std::string line;
  while (std::getline(stream, line))
  {
    output << line << '\n';
  }

  process.wait();
  return output.str();
}

bool m2::ElxUtil::CheckVersion(std::string executablePath,
                               std::string version_regex,
                               std::string)
{
  MITK_INFO << "Check [" + executablePath + "] ";
  // Poco::Pipe outPipe;
  // Poco::PipeInputStream istr(outPipe);
  // Poco::ProcessHandle ph(Poco::Process::launch(executablePath, args, nullptr, &outPipe, nullptr));
  // ph.wait();
  std::vector<std::string> args;
  args.push_back("--version");
  std::string output;
  try{
    output = m2::ElxUtil::run(executablePath, args);
  }catch(std::exception& e){
    MITK_ERROR << "m2::ElxUtil::run Faild " << e.what();
    return false;
  }  
  
  auto pass = std::regex_search(output, std::regex{version_regex});
  if (pass)
    MITK_INFO << "-> " << output;
  else{
    MITK_INFO << "Check Faild " << output;
    MITK_INFO << "Regex:" << version_regex;
  }
  return pass;
}

/**
 * @brief CreatePath can be used to normalize and join path arguments
 * Example call:
 * CreatPath({"this/is/a/directory/path/with/or/without/a/slash/","/","test"});
 * @param args is a vector of strings
 * @return std::string
 */
std::string m2::ElxUtil::JoinPath(std::vector<std::string> &&args)
{

  return itksys::SystemTools::CollapseFullPath(itksys::SystemTools::JoinPath(args));
}

