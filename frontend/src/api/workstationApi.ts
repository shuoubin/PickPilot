import type {
  CreateWorkstationRequest,
  CreateWorkstationResponse,
  DeleteWorkstationRequest,
  DeleteWorkstationResponse,
  GetWorkstationsResponse,
} from "../types/workstation";
import { getJson, postJson } from "./client";

export const getWorkstations = (): Promise<GetWorkstationsResponse> =>
  getJson("/api/workstations", { fallbackMessage: "获取工位列表失败" });

export const createWorkstation = (
  request: CreateWorkstationRequest,
): Promise<CreateWorkstationResponse> =>
  postJson("/api/workstation", request, { fallbackMessage: "创建工位失败" });

export const deleteWorkstation = async (
  request: DeleteWorkstationRequest,
): Promise<DeleteWorkstationResponse> => {
  return (
    (await postJson<DeleteWorkstationResponse>(
      "/api/workstation/delete",
      request,
      {
        fallbackMessage: "删除工位失败",
        emptyBodyOk: true,
      },
    )) ?? {}
  );
};
