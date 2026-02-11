"use client";
import React, { useState } from "react";
import {
  Alert,
  message,
  Skeleton,
  Table,
  Button,
  Space,
  Modal,
  Input,
} from "antd";
import type { TableColumnsType } from "antd";
import type { WorkstationInfo } from "../types/workstation";
import NewWorkstationComponent from "./NewWorkstationComponent";
import DeleteConfirmComponent from "./DeleteConfirmComponent";
import { useMutation, useQueryClient } from "@tanstack/react-query";
import { deleteWorkstation, updateNecessi } from "../api/MonitorAPI";
import { useMonitor } from "../context/MonitorContext";

interface WorkstationDisplayInfo extends WorkstationInfo {
  serverName: string;
  serverIp: string;
}

const WorkstationComponent: React.FC = () => {
  const {
    workstations: rawWorkstations,
    isWorkstationPending: isPending,
    workstationError: error,
    servers,
  } = useMonitor();
  if (isPending) {
    return <Skeleton active />;
  }

  if (error) {
    return (
      <Alert
        message={"获取工作站信息失败" + error.message}
        type="error"
        showIcon
      />
    );
  }

  const serverMap = new Map(
    servers.map((s) => [s.id, { name: s.name, ip: s.ip }]),
  );
  const workstations: WorkstationDisplayInfo[] = rawWorkstations.map((w) => {
    const server = serverMap.get(w.server_id);
    return { ...w, serverName: server?.name ?? "", serverIp: server?.ip ?? "" };
  });

  return (
    <>
      <WorkstationLists workstations={workstations} />
      <NewWorkstationComponent />
    </>
  );
};

const WorkstationLists = ({
  workstations,
}: {
  workstations: WorkstationInfo[];
}) => {
  const WorksationColumns: TableColumnsType<WorkstationInfo> = [
    {
      title: "名称",
      dataIndex: "name",
      key: "name",
      render(value, record) {
        return (
          <a href={record.app_link} target="_blank">
            {value}
          </a>
        );
      },
    },
    { title: "服务器名称", dataIndex: "serverName", key: "serverName" },
    {
      title: "操作",
      key: "action",
      render: (value: WorkstationInfo) => (
        <WorkstationActionButtons workstation={value} />
      ),
    },
    { title: "描述", dataIndex: "description", key: "description" },
  ];

  return (
    <Table<WorkstationInfo>
      rowKey={(e: WorkstationInfo) => e.id}
      columns={WorksationColumns}
      dataSource={workstations}
    />
  );
};

const WorkstationActionButtons = ({
  workstation,
}: {
  workstation: WorkstationInfo;
}) => {
  const queryClient = useQueryClient();
  const [isModalOpen, setIsModalOpen] = useState(false);
  const [version, setVersion] = useState<string>("");

  const updateMutation = useMutation({
    mutationFn: updateNecessi,
    onSuccess: () => {
      message.success("更新necessi成功");
      setIsModalOpen(false);
    },
    onError: (error) => {
      message.error("更新necessi失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["containerData"] }),
  });

  const deleteMutation = useMutation({
    mutationFn: deleteWorkstation,
    onSuccess: () => {
      message.success("删除工作站成功");
    },
    onError: (error) => {
      message.error("删除工作站失败: " + error.message);
    },
    onSettled: () =>
      queryClient.invalidateQueries({ queryKey: ["workstationData"] }),
  });

  const isCurrentActionPending =
    updateMutation.isPending || deleteMutation.isPending;

  const handleOk = () => {
    updateMutation.mutate({
      workstation_id: workstation.id,
      version: version,
    });
  };

  return (
    <Space>
      <Button
        type="link"
        onClick={() => {
          setIsModalOpen(true);
        }}
        disabled={isCurrentActionPending}
        loading={updateMutation.isPending}
      >
        更新
      </Button>
      <DeleteConfirmComponent
        confirm={() => {
          deleteMutation.mutate({ id: workstation.id });
        }}
      ></DeleteConfirmComponent>

      <Modal
        title="更新 necessi 服务"
        open={isModalOpen}
        onOk={handleOk}
        onCancel={() => setIsModalOpen(false)}
        confirmLoading={updateMutation.isPending}
      >
        <Input
          value={version}
          onChange={(e) => {
            setVersion(e.target.value);
          }}
          placeholder="请输入版本号，例如: latest, 1.0.0"
        />
      </Modal>
    </Space>
  );
};

export default WorkstationComponent;
