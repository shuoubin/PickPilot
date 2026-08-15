import { Alert } from "antd";

// 列表页查询失败的统一错误提示（prefix 保持各页面原有文案）
export default function ListErrorAlert({
  prefix,
  error,
}: {
  prefix: string;
  error: Error;
}) {
  return (
    <Alert type="error" showIcon message={`${prefix}: ${error.message}`} />
  );
}
