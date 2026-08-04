import type { ContainerInfo, ContainerStatus } from "./container";
import type { BottomScanPos } from "./productionReport";

export interface WorkstationInfo {
  id: string;
  name: string;
  site_id: string;
  site_name?: string;
  envs?: string[];
  vip: string;
  container?: ContainerInfo;
  description?: string;
  bottom_scan_pos?: BottomScanPos;
}

export interface WorkstationDisplayInfo extends WorkstationInfo {
  imageVersion?: string;
  status?: ContainerStatus;
}

export interface Param {
  node_name: string;
  key: string;
  value: string;
  type: number;
}

export interface CreateWorkstationRequest {
  name: string;
  site_id: string;
  site_name?: string;
  envs: string[];
  vip: string;
  params: Param[];
  description?: string;
  config_json?: string;
  production_code?: string;
  workstation_number?: number;
}

export interface GetWorkstationResponse {
  workstations: WorkstationInfo[];
}

export interface NecessiVersion {
  version: string;
  is_local: boolean;
}

export interface GetNecessiVersionListRequest {
  workstation_id: string;
  vip: string;
}

export interface GetNecessiVersionListResponse {
  list: NecessiVersion[];
  message?: string;
}

export interface PullNecessiVersionRequest {
  workstation_id: string;
  version: string;
  vip: string;
}

export interface PullNecessiVersionResponse {
  message?: string;
}
