export interface WorkstationInfo {
  id: string;
  name: string;
  description: string;
  server_id: string;
}

export interface Param {
  node_name: string;
  key: string;
  value: string;
  type: number;
}

export interface CreateWorkstationRequest {
  name: string;
  description: string;
  server_id: string;
  params: Param[];
  envs: string[];
  config_json?: string;
}
