import type {
  CreateUserRequest,
  CreateUserResponse,
  DeleteUserRequest,
  DeleteUserResponse,
  GetCurrentUserResponse,
  ListUsersResponse,
  LoginRequest,
  LoginResponse,
  UpdateUserRequest,
  UpdateUserResponse,
} from "../types/user";
import { getJson, postJson } from "./client";

export const login = async (request: LoginRequest): Promise<LoginResponse> => {
  return postJson<LoginResponse>("/api/auth/login", request, {
    fallbackMessage: "登录失败",
    notFoundMessage: "登录接口不存在，请确认后端已更新并重启",
  });
};

export const getCurrentUser = (): Promise<GetCurrentUserResponse> =>
  getJson("/api/auth/me", { fallbackMessage: "获取当前用户失败" });

export const listUsers = (): Promise<ListUsersResponse> =>
  getJson("/api/users", { fallbackMessage: "获取用户列表失败" });

export const createUser = (
  request: CreateUserRequest,
): Promise<CreateUserResponse> =>
  postJson("/api/user", request, { fallbackMessage: "创建用户失败" });

export const updateUser = (
  request: UpdateUserRequest,
): Promise<UpdateUserResponse> =>
  postJson("/api/user/update", request, { fallbackMessage: "更新用户失败" });

export const deleteUser = (
  request: DeleteUserRequest,
): Promise<DeleteUserResponse> =>
  postJson("/api/user/delete", request, { fallbackMessage: "删除用户失败" });
