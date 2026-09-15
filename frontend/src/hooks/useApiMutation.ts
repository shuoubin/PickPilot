import { App } from "antd";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import type { QueryKey } from "@tanstack/react-query";

interface ApiMutationOptions<TData, TVars> {
  mutationFn: (vars: TVars) => Promise<TData>;
  /** 成功提示：固定文案或从响应中提取；不传则不提示 */
  successMessage?: string | ((data: TData) => string);
  /** 成功后自动失效的缓存键 */
  invalidateKeys?: QueryKey | QueryKey[];
  /** 额外成功回调（先于提示执行，常用于关闭弹窗/重置表单） */
  onSuccess?: (data: TData, vars: TVars) => void;
  /** 失败提示前缀；默认直接透出后端 message */
  errorPrefix?: string;
}

// 统一封装 mutation 的成功/失败提示与缓存失效，
// 页面里不再重复 message + invalidateQueries 样板代码
export function useApiMutation<TData = unknown, TVars = void>(
  options: ApiMutationOptions<TData, TVars>,
) {
  const queryClient = useQueryClient();
  const { message } = App.useApp();
  return useMutation<TData, Error, TVars>({
    mutationFn: options.mutationFn,
    onSuccess: (data, vars) => {
      options.onSuccess?.(data, vars);
      if (options.successMessage) {
        message.success(
          typeof options.successMessage === "function"
            ? options.successMessage(data)
            : options.successMessage,
        );
      }
      for (const key of toQueryKeys(options.invalidateKeys)) {
        void queryClient.invalidateQueries({ queryKey: key });
      }
    },
    onError: (error) => {
      message.error(
        options.errorPrefix
          ? `${options.errorPrefix}: ${error.message}`
          : error.message,
      );
    },
  });
}

function toQueryKeys(keys?: QueryKey | QueryKey[]): QueryKey[] {
  if (!keys) {
    return [];
  }
  // 区分单键（如 ["sites"]）与键数组（如 [["sites"], ["users"]]）
  return Array.isArray(keys[0]) ? (keys as QueryKey[]) : [keys as QueryKey];
}
