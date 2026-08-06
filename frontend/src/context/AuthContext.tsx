import { createContext, useContext } from "react";
import type { LoginRequest, UserInfo } from "../types/user";

export interface AuthContextValue {
  user: UserInfo | null;
  isAuthenticated: boolean;
  isAdmin: boolean;
  canWrite: boolean;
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
