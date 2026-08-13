void ExitHandler(int signal) {
  LOG(INFO) << "Received signal: " << signal;
}

int main(int argc, char **argv) {
  setenv("TZ", "Asia/Shanghai", 1);
  tzset();

  signal(SIGINT, ExitHandler);
  signal(SIGTERM, ExitHandler);

  absl::ParseCommandLine(argc, argv);
  absl::InitializeLog();
  absl::SetMinLogLevel(absl::LogSeverityAtLeast::kInfo);
  absl::SetStderrThreshold(absl::LogSeverityAtLeast::kInfo);
}
