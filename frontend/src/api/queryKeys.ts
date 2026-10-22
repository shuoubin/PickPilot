// react-query 缓存键统一在此定义，避免魔法字符串散落各处。
// 注意：键值与历史值保持一致（含 serverVersions 的 null 值），
// 保证缓存/失效语义不变。
export const queryKeys = {
  sites: ["sites"] as const,
  servers: ["servers"] as const,
  users: ["users"] as const,
  workstations: ["workstations"] as const,
  devices: ["devices"] as const,
  serverVersions: (serverId: string | null) =>
    ["serverVersions", serverId] as const,
  updateVersionData: ["updateVersionData"] as const,
  agentVersions: (serverId: string | null) =>
    ["agentVersions", serverId] as const,
  agentCurrentConfig: (serverId: string | null) =>
    ["agentCurrentConfig", serverId] as const,
  agentUpdateVersionData: ["agentUpdateVersionData"] as const,
  batchJobs: ["batchJobs"] as const,
  batchJob: (jobId: string) => ["batchJob", jobId] as const,
};
