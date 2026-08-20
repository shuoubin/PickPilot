export interface UpdateNecessiRequest {
  workstation_id: string;
  version: string;
}

export interface UpdateNecessiResponse {
  container_id?: string;
  message?: string;
}
