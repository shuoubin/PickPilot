import type { ContainerInfo } from "./container";
import type { BottomScanPos } from "./productionReport";

export interface WorkstationInfo {
  id: string;
  name: string;
  description: string;
  vip?: string;
  vport?: number;
  app_link: string;
  container?: ContainerInfo;
  bottom_scan_pos?: BottomScanPos;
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
  vip: string;
  vport: number;
  app_link: string;
  params: Param[];
  envs: string[];
  config_json?: string;
  bottom_scan_pos: BottomScanPos;
}

export interface GetWorkstationResponse {
  workstations: WorkstationInfo[];
}
