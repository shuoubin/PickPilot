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
