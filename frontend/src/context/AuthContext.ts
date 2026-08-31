import { createContext, useContext } from "react";
import type { LoginRequest, UserInfo } from "../types/user";

export interface AuthContextValue {
  user: UserInfo | null;
  isAuthenticated: boolean;
  isAdmin: boolean;
  /** 写操作权限（更新/删除/服务器管理等），仅管理员；对齐 develop 分支的 canWrite */
  canWrite: boolean;
  /** 容器启停权限（启动/停止/重启），登录用户即可，含场地用户 */
  canControlContainers: boolean;
  login: (request: LoginRequest) => Promise<void>;
  logout: () => void;
}

export const AuthContext = createContext<AuthContextValue | null>(null);

export const useAuth = (): AuthContextValue => {
  const context = useContext(AuthContext);
  if (!context) {
    throw new Error("useAuth必须在AuthProvider内使用");
  }
  return context;
};
