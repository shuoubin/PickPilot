export interface UpdateNecessiRequest {
  workstation_id: string;
  version: string;
}

export interface UpdateNecessiResponse {
  container_id?: string;
  message?: string;
}

/** 版本更新记录（necessi.update_version 集合，deploy 成功后由后端写入） */
export interface UpdateVersionRecord {
  id?: string;
  workstation_id?: string;
  version?: string;
  update_time?: number | string; // epoch 毫秒（protobuf int64 JSON 可能为字符串）
  container_name?: string;
  image?: string;
  previous_version?: string;
}

export interface QueryUpdateVersionRequest {
  start_time: number;
  end_time: number;
  workstation_id: string;
  page_size: number;
  page_offset: number;
  site_id?: string;
}

export interface QueryUpdateVersionResponse {
  records: UpdateVersionRecord[];
  total_count?: number | string; // uint64 JSON 可能为字符串
}

// ============ Agent 版本更新记录 ============

/** agent 更新记录（necessi.agent_update_version，update 成功回复后由后端写入） */
export interface AgentUpdateRecord {
  id?: string;
  server_id?: string;
  version?: string;
  previous_version?: string;
  update_time?: number | string; // epoch 毫秒（protobuf int64 JSON 可能为字符串）
  result?: string; // acknowledged | confirmed | failed
  config_overrides?: string; // 覆盖参数 JSON 快照（审计）
}

export interface QueryAgentUpdateVersionRequest {
  server_id: string;
  start_time: number;
  end_time: number;
  page_size: number;
  page_offset: number;
  site_id: string;
}

export interface QueryAgentUpdateVersionResponse {
  records: AgentUpdateRecord[];
  total_count?: number | string; // uint64 JSON 可能为字符串
  message?: string;
}
