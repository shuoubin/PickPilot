export interface UpdateVersionRecord {
  id: string;
  workstation_id: string;
  version: string;
  update_time: string;
  container_name: string;
  image: string;
  previous_version: string;
}

export interface QueryUpdateVersionRequest {
  start_time: string;
  end_time: string;
  workstation_id: string;
  page_size: number;
  page_offset: number;
  site_id?: string;
}

export interface QueryUpdateVersionResponse {
  records: UpdateVersionRecord[];
  total_count: string;
}
