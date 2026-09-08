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

export const login = (request: LoginRequest): Promise<LoginResponse> =>
  postJson<LoginResponse>("/api/auth/login", request, {
    fallbackMessage: "登录失败",
    notFoundMessage: "登录接口不存在，请确认后端已更新并重启",
  });

// /api/auth/me 检测到本次请求缺认证 cookie（WS 握手凭据）时抛出：
// 后端已在响应里补种 cookie，调用方可立即重试；连续缺失说明 cookie
// 无法种下（如浏览器禁用），由调用方决定兜底动作。
// 仅 WS 重连场景需要 throwOnCookieMissing（据此立即重连/兜底登出）；
// 启动恢复会话场景不抛（/me 已补种 cookie，按正常成功处理即可）。
export class AuthCookieMissingError extends Error {
  constructor() {
    super("auth cookie missing");
    this.name = "AuthCookieMissingError";
  }
}

export const getCurrentUser = (options?: {
  throwOnCookieMissing?: boolean;
}): Promise<GetCurrentUserResponse> =>
  getJson("/api/auth/me", {
    fallbackMessage: "获取当前用户失败",
    onResponse: (response) => {
      if (
        options?.throwOnCookieMissing &&
        response.headers.get("X-Auth-Cookie") === "missing"
      ) {
        throw new AuthCookieMissingError();
      }
    },
  });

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
