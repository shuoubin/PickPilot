import React from "react";
import { Card } from "antd";
import UpdateVersionComponent from "../components/UpdateVersionComponent";

// 「更新镜像记录」页面（对应旧 develop 分支 Collapse 面板 key "3"）
const UpdateVersionPage: React.FC = () => (
  <Card title="更新记录">
    <UpdateVersionComponent />
  </Card>
);

export default UpdateVersionPage;
