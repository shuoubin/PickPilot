import { useMemo } from "react";
import { Alert, Button, Modal, Space, Table, Tag } from "antd";
import type { TableColumnsType } from "antd";
import { useQuery } from "@tanstack/react-query";
import { queryKeys } from "../api/queryKeys";
import { getServerVersions, pullServerVersion } from "../api/serverApi";
import { useApiMutation } from "../hooks/useApiMutation";
import type { NecessiVersion } from "../types/server";
import { compareDotVersions } from "../utils/compareDotVersions";

interface ServerVersionsModalProps {
  serverId: string | null;
  serverName: string;
  open: boolean;
  onClose: () => void;
}

// necessi 镜像版本：本地/远程分组，非本地版本可拉取
export default function ServerVersionsModal({
  serverId,
  serverName,
  open,
  onClose,
}: ServerVersionsModalProps) {
  const queryKey = queryKeys.serverVersions(serverId);

  const { data, isPending, error, refetch } = useQuery({
    queryKey,
    queryFn: () => getServerVersions({ id: serverId ?? "" }),
    enabled: open && serverId != null,
  });

  const pullMutation = useApiMutation({
    mutationFn: ({ version }: { version: string }) =>
      pullServerVersion({ id: serverId ?? "", version }),
    successMessage: "镜像拉取成功",
    onSuccess: () => void refetch(),
  });

  const { localVersions, remoteVersions } = useMemo(() => {
    const byNewest = (a: NecessiVersion, b: NecessiVersion) =>
      compareDotVersions(b.version, a.version);
    const versions = data?.versions ?? [];
    return {
      localVersions: versions.filter((item) => item.is_local).sort(byNewest),
      remoteVersions: versions.filter((item) => !item.is_local).sort(byNewest),
    };
  }, [data]);

  const columns: TableColumnsType<NecessiVersion> = [
    { title: "版本", dataIndex: "version", key: "version" },
    {
      title: "来源",
      key: "source",
      render: (_: unknown, record) =>
        record.is_local ? (
          <Tag color="green">本地</Tag>
        ) : (
          <Tag color="blue">远程</Tag>
        ),
    },
    {
      title: "操作",
      key: "action",
      render: (_: unknown, record) =>
        record.is_local ? null : (
          <Button
            size="small"
            loading={
              pullMutation.isPending &&
              pullMutation.variables?.version === record.version
            }
            onClick={() => pullMutation.mutate({ version: record.version })}
          >
            拉取
          </Button>
        ),
    },
  ];

  return (
    <Modal
      title={`necessi 镜像版本 - ${serverName}`}
      open={open}
      onCancel={onClose}
      footer={null}
      width={640}
    >
      <Space direction="vertical" style={{ width: "100%" }} size="middle">
        <Space>
          <Button onClick={() => void refetch()} loading={isPending}>
            刷新
          </Button>
          <span style={{ color: "rgba(0,0,0,0.45)", fontSize: 12 }}>
            远程镜像可拉取到该服务器
          </span>
        </Space>
        {data?.message ? (
          <Alert type="warning" showIcon message={data.message} />
        ) : null}
        {error ? (
          <Alert
            type="error"
            showIcon
            message={"加载版本失败: " + error.message}
          />
        ) : null}
        <Table<NecessiVersion>
          rowKey="version"
          loading={isPending}
          columns={columns}
          dataSource={[...localVersions, ...remoteVersions]}
          pagination={false}
          size="small"
        />
      </Space>
    </Modal>
  );
}
